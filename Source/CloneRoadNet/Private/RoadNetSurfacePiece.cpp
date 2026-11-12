// Copyright KopherBit. All Rights Reserved.

#include "RoadNetSurfacePiece.h"
#include "CloneRoadNetModule.h"
#include "RoadNetOutlineComponent.h"
#include "RoadNetSurfaceMeshBuilder.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/CollisionProfile.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"

namespace
{
	const TCHAR* BasicShapeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");

	/* Positions closer than this (cm) count as unchanged when diffing an edit. */
	constexpr double MoveTolerance = 0.01;
}

ARoadNetSurfacePiece::ARoadNetSurfacePiece()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	Outline = CreateDefaultSubobject<URoadNetOutlineComponent>(TEXT("Outline"));
	Outline->SetupAttachment(SceneRoot);
	Outline->ClearSplinePoints(false);
	Outline->SetClosedLoop(true, false);

	SurfaceMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SurfaceMesh"));
	SurfaceMesh->SetupAttachment(SceneRoot);
	SurfaceMesh->bUseAsyncCooking = true;
}

void ARoadNetSurfacePiece::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	/* Runs after every viewport edit of the outline (the spline editor re-runs construction). */
	if (Outline != nullptr)
	{
		Outline->Normalize();
		SyncLinkedPoints();
	}
	RebuildMesh();
}

void ARoadNetSurfacePiece::InitFromPolygon(const FString& InProject, const FRoadNetSurfacePolygon& Polygon,
	const FRoadNetCategorySetting& InCategory, const FColor& InColor, UMaterialInterface* InMaterial, const FTransform& InMapTransform)
{
	Project = InProject;
	PolygonId = Polygon.Id;
	Label = Polygon.Label;
	CategorySetting = InCategory;
	Color = InColor;
	Material = InMaterial;
	MapTransform = InMapTransform;

	TArray<FVector> WorldPoints;
	for (const FVector& P : Polygon.Points) WorldPoints.Add(MapTransform.TransformPosition(P));
	Outline->SetPoints(WorldPoints, Polygon.PointIds);

	RefreshCache();
	RebuildMesh();
}

void ARoadNetSurfacePiece::GetMapPolygon(FRoadNetSurfacePolygon& Out) const
{
	Out.Id = PolygonId;
	Out.Label = Label;
	Out.Points.Reset();
	Out.PointIds.Reset();
	if (Outline == nullptr) return;

	for (int32 i = 0; i < Outline->GetNumberOfSplinePoints(); ++i)
	{
		const FVector World = Outline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::World);
		Out.Points.Add(MapTransform.InverseTransformPosition(World));
		Out.PointIds.Add(Outline->GetPointId(i));
	}
}

void ARoadNetSurfacePiece::AssignPointId(int32 PointIndex, FName Id)
{
	Modify();
	Outline->Modify();
	Outline->SetPointId(PointIndex, Id);
	RefreshCache();
	UpdatePointLabels();
}

void ARoadNetSurfacePiece::RefreshCache()
{
	CachedIdPositions.Reset();
	if (Outline == nullptr) return;
	for (int32 i = 0; i < Outline->GetNumberOfSplinePoints(); ++i)
	{
		const FName Id = Outline->GetPointId(i);
		if (!Id.IsNone()) CachedIdPositions.Add(Id, Outline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local));
	}
}

void ARoadNetSurfacePiece::SyncLinkedPoints()
{
	/* Find shared points whose LOCAL position changed (moving the whole actor does not count as an edit). */
	TArray<TPair<FName, FVector>> Moved;
	for (int32 i = 0; i < Outline->GetNumberOfSplinePoints(); ++i)
	{
		const FName Id = Outline->GetPointId(i);
		if (Id.IsNone()) continue;
		const FVector* Old = CachedIdPositions.Find(Id);
		if (Old != nullptr && !Old->Equals(Outline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local), MoveTolerance))
		{
			Moved.Emplace(Id, Outline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::World));
		}
	}
	RefreshCache();

	UWorld* World = GetWorld();
	if (!bLinkSharedPoints || Moved.Num() == 0 || World == nullptr) return;

	for (TActorIterator<ARoadNetSurfacePiece> It(World); It; ++It)
	{
		if (*It == this || It->Project != Project) continue;
		for (const TPair<FName, FVector>& M : Moved)
		{
			It->ApplyLinkedPoint(M.Key, M.Value);
		}
	}
}

void ARoadNetSurfacePiece::ApplyLinkedPoint(FName Id, const FVector& WorldLocation)
{
	bool bChanged = false;
	for (int32 i = 0; i < Outline->GetNumberOfSplinePoints(); ++i)
	{
		if (Outline->GetPointId(i) != Id) continue;
		if (Outline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::World).Equals(WorldLocation, MoveTolerance)) continue;
		if (!bChanged)
		{
			Modify();
			Outline->Modify();
			bChanged = true;
		}
		Outline->SetLocationAtSplinePoint(i, WorldLocation, ESplineCoordinateSpace::World, false);
	}
	if (!bChanged) return;

	Outline->UpdateSpline();
	Outline->MarkRenderStateDirty();
	/* Refresh the cache first so this piece's own next construction does not echo the move back. */
	RefreshCache();
	RebuildMesh();
}

void ARoadNetSurfacePiece::RebuildMesh()
{
	if (SurfaceMesh == nullptr || Outline == nullptr) return;
	SurfaceMesh->ClearAllMeshSections();

	FRoadNetSurfacePolygon Poly;
	GetMapPolygon(Poly);

	FRoadNetMeshData MD;
	if (Poly.Points.Num() >= 3
		&& RoadNetSurfaceMeshBuilder::BuildPolygon(Poly.Points, CategorySetting.Height, CategorySetting.bWalls, FVector::ZeroVector, Color, MD))
	{
		/* Built in map space (continuous UVs across pieces) → this actor's local space. */
		const FTransform MapToLocal = MapTransform * GetActorTransform().Inverse();
		for (FVector& V : MD.Verts) V = MapToLocal.TransformPosition(V);
		for (FVector& N : MD.Normals) N = MapToLocal.TransformVectorNoScale(N);
		for (FProcMeshTangent& T : MD.Tangents) T.TangentX = MapToLocal.TransformVectorNoScale(T.TangentX);

		SurfaceMesh->CreateMeshSection(0, MD.Verts, MD.Tris, MD.Normals, MD.UVs, MD.Colors, MD.Tangents, CategorySetting.bCollision);
		SurfaceMesh->SetCollisionProfileName(CategorySetting.bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);

		UMaterialInterface* Mat = Material;
		if (Mat == nullptr)
		{
			if (FallbackMaterial == nullptr)
			{
				if (UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterialPath))
				{
					FallbackMaterial = UMaterialInstanceDynamic::Create(Parent, this);
				}
			}
			if (FallbackMaterial != nullptr) FallbackMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(Color));
			Mat = FallbackMaterial;
		}
		SurfaceMesh->SetMaterial(0, Mat);
	}
	else if (Poly.Points.Num() > 0)
	{
		/* Typically a transient self-intersection while dragging a point. */
		UE_LOG(LogRoadNet, Verbose, TEXT("[%s] Outline cannot be triangulated (self-intersecting?)."), *GetName());
	}

	UpdatePointLabels();
}

void ARoadNetSurfacePiece::UpdatePointLabels()
{
	/* Rebuild from scratch: cheap (few points) and avoids stale labels when the point count changes. */
	for (UTextRenderComponent* Text : PointLabels)
	{
		if (Text != nullptr) Text->DestroyComponent();
	}
	PointLabels.Reset();

	if (!bShowPointLabels || Outline == nullptr) return;

	const float TextSize = FMath::Max(PointLabelSize, 1.0f);
	for (int32 i = 0; i < Outline->GetNumberOfSplinePoints(); ++i)
	{
		UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
		if (Text == nullptr) continue;

		const FName Id = Outline->GetPointId(i);
		Text->SetupAttachment(Outline);
		Text->bIsEditorOnly = true;         /* never cooked into a build */
		Text->RegisterComponent();
		Text->SetHiddenInGame(true);
		Text->SetText(FText::FromString(FString::Printf(TEXT("%d %s"), i, Id.IsNone() ? TEXT("new") : *Id.ToString())));
		Text->SetWorldSize(TextSize);
		Text->SetTextRenderColor(Id.IsNone() ? FColor::Cyan : FColor::Yellow);
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextCenter);

		/* Sit just above the surface; lie flat facing up (readable from a top-down editing view). */
		const FVector L = Outline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::Local);
		Text->SetRelativeLocation(L + FVector(0.0f, 0.0f, CategorySetting.Height + TextSize * 0.5f));
		Text->SetRelativeRotation(FRotator(90.0f, 0.0f, 0.0f));
		PointLabels.Add(Text);
	}
}
