// Copyright KopherBit. All Rights Reserved.

#include "RoadNetDrivePath.h"
#include "CloneRoadNetModule.h"
#include "RoadNetOutlineComponent.h"
#include "RoadNetTrafficManager.h"
#include "Components/SceneComponent.h"
#include "Components/LineBatchComponent.h"

namespace
{
	/* Turns slightly grey so lanes and junction paths can still be told apart. */
	const FLinearColor LaneColor(1.0f, 1.0f, 1.0f);
	const FLinearColor TurnColor(0.75f, 0.75f, 0.75f);
}

ARoadNetDrivePath::ARoadNetDrivePath()
{
	PrimaryActorTick.bCanEverTick = false;
	/* Editing aid only — not cooked into builds. */
	bIsEditorOnlyActor = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	Path = CreateDefaultSubobject<URoadNetOutlineComponent>(TEXT("Path"));
	Path->SetupAttachment(SceneRoot);
	Path->bClosedOutline = false;
	Path->ClearSplinePoints(false);
	Path->SetUnselectedSplineSegmentColor(LaneColor);

	Visual = CreateDefaultSubobject<ULineBatchComponent>(TEXT("Visual"));
	Visual->SetupAttachment(SceneRoot);
	Visual->SetHiddenInGame(true);
}

void ARoadNetDrivePath::Init(ARoadNetTrafficManager* InManager, const FString& InProject, const FString& InPathId, bool bInTurn,
	const TArray<int32>& InWaypointIds)
{
	Manager = InManager;
	Project = InProject;
	PathId = InPathId;
	bTurn = bInTurn;
	WaypointIds = InWaypointIds;
	Path->SetUnselectedSplineSegmentColor(bTurn ? TurnColor : LaneColor);
	SyncFromManager();
}

FVector ARoadNetDrivePath::GetPointLocation(int32 Index) const
{
	return Path->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World);
}

void ARoadNetDrivePath::SyncFromManager()
{
	if (Manager == nullptr) return;
	const FRoadNetDriveData& Data = Manager->GetDriveData();
	const FTransform& T = Manager->GetActorTransform();
	TArray<FVector> Points;
	for (int32 Id : WaypointIds)
	{
		if (Data.Waypoints.IsValidIndex(Id)) Points.Add(T.TransformPosition(Data.Waypoints[Id].Location + FVector(0.0, 0.0, EditLift)));
	}
	Path->SetPoints(Points, {});
	DrawVisual();
}

void ARoadNetDrivePath::DrawVisual()
{
	if (Visual == nullptr) return;
	Visual->Flush();
	const FLinearColor& Color = bTurn ? TurnColor : LaneColor;
	const int32 N = Path->GetNumberOfSplinePoints();
	for (int32 i = 0; i < N; ++i)
	{
		const FVector P = GetPointLocation(i);
		Visual->DrawPoint(P, Color, 8.0f, SDPG_Foreground);
		if (i > 0) Visual->DrawLine(GetPointLocation(i - 1), P, Color, SDPG_Foreground, 4.0f);
	}
}

void ARoadNetDrivePath::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (Path == nullptr) return;
	Path->Normalize();
	if (Manager == nullptr) return;

	/* Move-only: added / deleted points would break the waypoint ids and links. */
	if (Path->GetNumberOfSplinePoints() != WaypointIds.Num())
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Waypoints can only be moved, not added or deleted — restored %d point(s)."),
			*GetName(), WaypointIds.Num());
		SyncFromManager();
		return;
	}

	/* Keep the exported height (+ EditLift): only X / Y are edited. */
	const FRoadNetDriveData& Data = Manager->GetDriveData();
	const FTransform& T = Manager->GetActorTransform();
	bool bSnapped = false;
	for (int32 i = 0; i < WaypointIds.Num(); ++i)
	{
		if (!Data.Waypoints.IsValidIndex(WaypointIds[i])) continue;
		FVector Map = T.InverseTransformPosition(GetPointLocation(i));
		const double Z = Data.Waypoints[WaypointIds[i]].Location.Z + EditLift;
		if (!FMath::IsNearlyEqual(Map.Z, Z, 0.1))
		{
			Map.Z = Z;
			Path->SetLocationAtSplinePoint(i, T.TransformPosition(Map), ESplineCoordinateSpace::World, false);
			bSnapped = true;
		}
	}
	if (bSnapped) Path->UpdateSpline();
	DrawVisual();

	Manager->ApplyPathEdit(*this);
}
