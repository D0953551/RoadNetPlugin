// Copyright KopherBit. All Rights Reserved.

#include "RoadNetMarking.h"
#include "CloneRoadNetModule.h"
#include "RoadNetMarkingBuilder.h"
#include "RoadNetOutlineComponent.h"
#include "RoadNetSurfaceMeshBuilder.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	const TCHAR* BasicShapeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
}

ARoadNetMarking::ARoadNetMarking()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	Outline = CreateDefaultSubobject<URoadNetOutlineComponent>(TEXT("Outline"));
	Outline->SetupAttachment(SceneRoot);
	Outline->ClearSplinePoints(false);

	SurfaceMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SurfaceMesh"));
	SurfaceMesh->SetupAttachment(SceneRoot);
	SurfaceMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SurfaceMesh->SetCastShadow(false);
}

void ARoadNetMarking::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	/* Runs after every viewport edit of the outline. */
	if (Outline != nullptr) Outline->Normalize();
	RebuildMesh();
}

void ARoadNetMarking::InitFromShape(const FString& InProject, const FRoadNetMarkingShape& InShape, float InHeight,
	const FColor& InPaintColor, const FColor& InBaseColor, UMaterialInterface* InPaintMaterial, UMaterialInterface* InBaseMaterial,
	const FTransform& InMapTransform)
{
	Project = InProject;
	MarkingId = InShape.Id;
	SourceIds = InShape.SourceIds;
	Kind = InShape.Kind;
	Shape = InShape.Shape;
	Line = InShape.Line;
	Crosswalk = InShape.Crosswalk;
	Grid = InShape.Grid;
	PaintColorName = InShape.Color;
	Axis = InShape.Axis;
	JsonZ = InShape.JsonZ;
	Height = InHeight;
	PaintColor = InPaintColor;
	BaseColor = InBaseColor;
	PaintMaterial = InPaintMaterial;
	BaseMaterial = InBaseMaterial;
	MapTransform = InMapTransform;

	TArray<FVector> WorldPoints;
	for (const FVector& P : InShape.Points) WorldPoints.Add(MapTransform.TransformPosition(FVector(P.X, P.Y, 0.0)));
	Outline->bClosedOutline = (Shape != ERoadNetMarkingShape::Line);
	Outline->SetPoints(WorldPoints, {});

	RebuildMesh();
}

void ARoadNetMarking::GetMapShape(FRoadNetMarkingShape& Out) const
{
	Out.Id = MarkingId;
	Out.SourceIds = SourceIds;
	Out.Kind = Kind;
	Out.Color = PaintColorName;
	Out.Shape = Shape;
	Out.Axis = Axis;
	Out.JsonZ = JsonZ;
	Out.Line = Line;
	Out.Crosswalk = Crosswalk;
	Out.Grid = Grid;
	Out.Points.Reset();
	if (Outline == nullptr) return;
	for (int32 i = 0; i < Outline->GetNumberOfSplinePoints(); ++i)
	{
		Out.Points.Add(MapTransform.InverseTransformPosition(Outline->GetLocationAtSplinePoint(i, ESplineCoordinateSpace::World)));
	}
}

void ARoadNetMarking::AutoFitStripes()
{
	if (Shape != ERoadNetMarkingShape::Crosswalk)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Auto Fit Stripes only applies to crosswalks."), *GetName());
		return;
	}
	FRoadNetMarkingShape Current;
	GetMapShape(Current);
	Modify();
	Crosswalk.StripeCount = RoadNetMarkingBuilder::FitStripeCount(Current);
	RebuildMesh();
	UE_LOG(LogRoadNet, Log, TEXT("[%s] %d stripe(s) fit the crosswalk base."), *GetName(), Crosswalk.StripeCount);
}

UMaterialInterface* ARoadNetMarking::ResolveMaterial(UMaterialInterface* Assigned, TObjectPtr<UMaterialInstanceDynamic>& Fallback, const FColor& Color)
{
	if (Assigned != nullptr) return Assigned;
	if (Fallback == nullptr)
	{
		if (UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterialPath))
		{
			Fallback = UMaterialInstanceDynamic::Create(Parent, this);
		}
	}
	if (Fallback != nullptr) Fallback->SetVectorParameterValue(TEXT("Color"), FLinearColor(Color));
	return Fallback;
}

void ARoadNetMarking::RebuildMesh()
{
	if (SurfaceMesh == nullptr || Outline == nullptr) return;
	SurfaceMesh->ClearAllMeshSections();

	FRoadNetMarkingShape Current;
	GetMapShape(Current);
	if (Current.Points.Num() < 2) return;

	FRoadNetMeshData Paint;
	FRoadNetMeshData Base;
	int32 Dropped = 0;
	if (!RoadNetMarkingBuilder::BuildShape(Current, Height, PaintColor, BaseColor, Paint, Base, &Dropped))
	{
		/* Typically a transient self-intersection while dragging. */
		UE_LOG(LogRoadNet, Verbose, TEXT("[%s] Marking '%s' produced no geometry."), *GetName(), *MarkingId);
		return;
	}
	if (Dropped != LastDroppedStripes)
	{
		if (Dropped > 0)
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] %d of %d stripe(s) do not fit the crosswalk base and were dropped."),
				*GetName(), Dropped, Crosswalk.StripeCount);
		}
		LastDroppedStripes = Dropped;
	}

	/* Built in map space → this actor's local space. */
	const FTransform MapToLocal = MapTransform * GetActorTransform().Inverse();
	int32 Section = 0;
	auto AddSection = [&](FRoadNetMeshData& MD, UMaterialInterface* Material)
	{
		if (MD.IsEmpty()) return;
		for (FVector& V : MD.Verts) V = MapToLocal.TransformPosition(V);
		for (FVector& N : MD.Normals) N = MapToLocal.TransformVectorNoScale(N);
		for (FProcMeshTangent& T : MD.Tangents) T.TangentX = MapToLocal.TransformVectorNoScale(T.TangentX);
		SurfaceMesh->CreateMeshSection(Section, MD.Verts, MD.Tris, MD.Normals, MD.UVs, MD.Colors, MD.Tangents, false);
		SurfaceMesh->SetMaterial(Section, Material);
		++Section;
	};
	AddSection(Paint, ResolveMaterial(PaintMaterial, FallbackPaint, PaintColor));
	AddSection(Base, ResolveMaterial(BaseMaterial, FallbackBase, BaseColor));
}
