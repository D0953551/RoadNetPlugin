// Copyright KopherBit. All Rights Reserved.

#include "RoadNetTrafficManager.h"
#include "CloneRoadNetModule.h"
#include "RoadNetDriveParser.h"
#include "RoadNetVehicle.h"
#include "RoadNetDrivePath.h"
#include "Components/SceneComponent.h"
#include "Components/LineBatchComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "EngineUtils.h"

namespace
{
	/* CARLA cars with wheel bones (Wheel_Front_Left ...) that ship with this project. */
	const TCHAR* DefaultVehicleMeshes[] =
	{
		TEXT("/Game/Carla/Static/Car/4Wheeled/Tesla/SM_TeslaM3_v2.SM_TeslaM3_v2"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/Toyota_Prius/SK_Toyota_Prius.SK_Toyota_Prius"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/AudiA2/SK_Audi_A2.SK_Audi_A2"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/Citroen/SK_Citroen_C3.SK_Citroen_C3"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/Mini2021/SK_Mini2021.SK_Mini2021"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/Nissan_Micra/SK_Nissan_Micra.SK_Nissan_Micra"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/LincolnMKZ2020/SK_Lincoln_MKZ2020.SK_Lincoln_MKZ2020"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/BmwGranTourer/SK_BMW_Gran_Tourer.SK_BMW_Gran_Tourer"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/MercedesCCC/SK_MercedesCCC.SK_MercedesCCC"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/Leon/SK_Seat_Leon.SK_Seat_Leon"),
		TEXT("/Game/Carla/Static/Car/4Wheeled/AudiETron/SM_Etron.SM_Etron"),
	};

	void FillVehicleDefaults(TArray<FRoadNetVehicleType>& Types, TArray<FLinearColor>& Colors, TArray<FString>& Keywords, TArray<FName>& Params)
	{
		Types.Reset();
		for (const TCHAR* Path : DefaultVehicleMeshes)
		{
			FRoadNetVehicleType& T = Types.AddDefaulted_GetRef();
			T.SkeletalMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(Path));
		}
		/* Street mix: mostly white / black / grey / silver. */
		Colors = {
			FLinearColor(0.85f, 0.85f, 0.85f), FLinearColor(0.85f, 0.85f, 0.85f), FLinearColor(0.85f, 0.85f, 0.85f),
			FLinearColor(0.02f, 0.02f, 0.02f), FLinearColor(0.02f, 0.02f, 0.02f),
			FLinearColor(0.35f, 0.36f, 0.38f), FLinearColor(0.55f, 0.56f, 0.58f),
			FLinearColor(0.05f, 0.09f, 0.25f), FLinearColor(0.40f, 0.02f, 0.02f), FLinearColor(0.30f, 0.25f, 0.18f),
		};
		Keywords = { TEXT("Exterior"), TEXT("BodyW") };
		Params = { TEXT("Base Color"), TEXT("BaseColor"), TEXT("Color"), TEXT("Tint") };
	}

	const FName RoadNetTag = TEXT("RoadNet");
	/* Editable drive paths and their groups. Deliberately not "RoadNet", which the surface importer clears. */
	const FName RoadNetDriveTag = TEXT("RoadNetDrive");
	/* Actor tag + CloneSegCapture class of the cars. */
	const FName VehicleTag = TEXT("Vehicle");

	const FName StateFree = TEXT("Free");

	/* Debug lines float above the road so the surface does not hide them. */
	constexpr float DebugLift = 30.0f;

	/* Speeds below this (cm/s) count as standing still. */
	constexpr float StandStill = 10.0f;

	/* Braking used to size how far ahead a car looks (cm/s²). */
	constexpr float LookaheadDeceleration = 250.0f;

	/* Exit room: cars slower than this (cm/s) count as standing, scanned up to this far past the junction (cm). */
	constexpr float ExitSlowSpeed = 300.0f;
	constexpr float ExitScan = 2000.0f;

	float KmhToCms(float Kmh) { return Kmh * (100000.0f / 3600.0f); }

	FString SanitizeName(const FString& In)
	{
		FString Out = In;
		for (TCHAR& C : Out)
		{
			if (!FChar::IsAlnum(C) && C != TEXT('_')) C = TEXT('_');
		}
		return Out;
	}

	FLinearColor LightColor(ERoadNetLight Light)
	{
		switch (Light)
		{
		case ERoadNetLight::Green:      return FLinearColor(0.0f, 1.0f, 0.1f);
		case ERoadNetLight::GreenYield: return FLinearColor(0.5f, 1.0f, 0.5f);
		case ERoadNetLight::Yellow:     return FLinearColor(1.0f, 0.85f, 0.0f);
		default:                        return FLinearColor(1.0f, 0.0f, 0.0f);
		}
	}
}

ARoadNetTrafficManager::ARoadNetTrafficManager()
{
	PrimaryActorTick.bCanEverTick = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	GraphLines = CreateDefaultSubobject<ULineBatchComponent>(TEXT("GraphLines"));
	GraphLines->SetupAttachment(SceneRoot);

	SignalLines = CreateDefaultSubobject<ULineBatchComponent>(TEXT("SignalLines"));
	SignalLines->SetupAttachment(SceneRoot);

	FillVehicleDefaults(VehicleTypes, PaintColors, PaintSlotKeywords, PaintParameterNames);

	Drivers.Add(CreateDefaultSubobject<URoadNetDefaultDriver>(TEXT("DefaultDriver")));

	/* A typical weekday: morning and evening peaks. */
	VehiclesPerHour = { 2, 1, 1, 1, 1, 2, 4, 8, 10, 8, 6, 6, 7, 6, 6, 7, 8, 10, 9, 7, 5, 4, 3, 2 };
}

// -------------------------------------------------------------------------
// Editor
// -------------------------------------------------------------------------

FString ARoadNetTrafficManager::GetJsonPath() const
{
	FString Path = DriveJsonFile.FilePath;
	if (FPaths::IsRelative(Path))
	{
		Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Path);
	}
	return Path;
}

void ARoadNetTrafficManager::LoadJson()
{
	FRoadNetDriveData NewData;
	FString Error;
	if (!RoadNetDriveParser::LoadFromFile(GetJsonPath(), NewData, Error))
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Load Json failed: %s"), *GetName(), *Error);
		return;
	}

	/* Editable paths belong to the old data. */
	ClearEditableWaypoints();

	Modify();
	Data = MoveTemp(NewData);
	MovedWaypoints.Reset();
	YawWaypoints.Reset();
	PendingEdits = 0;
	BuildRuntimeGraph();
	RefreshEntries();

	int32 NumExits = 0;
	for (const FRoadNetWaypoint& W : Data.Waypoints)
	{
		if (W.Next.Num() == 0) ++NumExits;
	}
	Summary = FString::Printf(TEXT("%s: %d waypoints, %d turns, %d signals, %d entries, %d exits"),
		*Data.Project, Data.Waypoints.Num(), Data.Turns.Num(), Data.Signals.Num(), EntryWaypoints.Num(), NumExits);
	UE_LOG(LogRoadNet, Log, TEXT("[%s] %s"), *GetName(), *Summary);

	DrawGraph();
}

void ARoadNetTrafficManager::ResetVehicleDefaults()
{
	Modify();
	FillVehicleDefaults(VehicleTypes, PaintColors, PaintSlotKeywords, PaintParameterNames);
}

void ARoadNetTrafficManager::RedrawDebug()
{
	DrawGraph();
}

void ARoadNetTrafficManager::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	/* Batched lines are not saved — redraw after load / move / property edits. */
	DrawGraph();
}

void ARoadNetTrafficManager::DrawGraph()
{
	if (GraphLines == nullptr) return;
	GraphLines->Flush();
	if (!bDrawWaypoints || Data.IsEmpty()) return;

	const FTransform& T = GetActorTransform();
	const FVector Lift(0.0, 0.0, DebugLift);
	const FLinearColor LaneColor(0.1f, 0.4f, 1.0f);
	const FLinearColor TurnColor(0.7f, 0.2f, 0.9f);

	for (int32 i = 0; i < Data.Waypoints.Num(); ++i)
	{
		const FRoadNetWaypoint& W = Data.Waypoints[i];
		const FVector A = T.TransformPosition(W.Location + Lift);
		for (int32 N : W.Next)
		{
			const FRoadNetWaypoint& WN = Data.Waypoints[N];
			const FVector B = T.TransformPosition(WN.Location + Lift);
			const FLinearColor& Color = (W.bJunction || WN.bJunction) ? TurnColor : LaneColor;
			/* An arrow every few segments shows the driving direction without cluttering. */
			if (i % 4 == 0) GraphLines->DrawDirectionalArrow(A, B, 60.0f, Color, 0.0f, SDPG_World, 4.0f);
			else GraphLines->DrawLine(A, B, Color, SDPG_World, 4.0f);
		}
		if (W.Previous.Num() == 0) GraphLines->DrawPoint(A, FLinearColor::Green, 30.0f, SDPG_World);
		else if (W.Next.Num() == 0) GraphLines->DrawPoint(A, FLinearColor::Red, 30.0f, SDPG_World);
		else GraphLines->DrawPoint(A, W.bJunction ? TurnColor : LaneColor, 6.0f, SDPG_World);
	}
}

void ARoadNetTrafficManager::DrawSignals()
{
	if (SignalLines == nullptr) return;
	SignalLines->Flush();
	if (!bDrawSignals) return;

	const FTransform& T = GetActorTransform();
	const FVector Lift(0.0, 0.0, DebugLift + 10.0f);
	for (int32 i = 0; i < Data.Turns.Num(); ++i)
	{
		const FRoadNetTurn& Turn = Data.Turns[i];
		if (Turn.Signal.IsNone() || Turn.Waypoints.Num() == 0) continue;
		const FRoadNetWaypoint& First = Data.Waypoints[Turn.Waypoints[0]];
		if (First.Previous.Num() == 0) continue;
		/* Stop line → second waypoint of the turn. */
		const FVector A = T.TransformPosition(Data.Waypoints[First.Previous[0]].Location + Lift);
		const FVector B = T.TransformPosition(Data.Waypoints[Turn.Waypoints[FMath::Min(1, Turn.Waypoints.Num() - 1)]].Location + Lift);
		SignalLines->DrawLine(A, B, LightColor(GetTurnLight(i)), SDPG_World, 20.0f);
	}
}

ERoadNetLight ARoadNetTrafficManager::GetTurnLight(int32 TurnIndex) const
{
	if (!Data.Turns.IsValidIndex(TurnIndex)) return ERoadNetLight::Green;
	const FRoadNetTurn& Turn = Data.Turns[TurnIndex];
	if (Turn.Signal.IsNone()) return ERoadNetLight::Green;
	const FRoadNetSignal* Signal = Data.FindSignal(Turn.Signal);
	return Signal ? EvalSignal(*Signal, Turn.Movement) : ERoadNetLight::Green;
}

ERoadNetLight ARoadNetTrafficManager::EvalSignal(const FRoadNetSignal& Signal, FName Movement) const
{
	const FSignalControl* Control = SignalControls.Find(Signal.Id);
	if (Control == nullptr) return Signal.GetLight(Movement, SimTime);
	switch (Control->Mode)
	{
	case ERoadNetSignalMode::HoldPhase:
		if (Signal.Phases.IsValidIndex(Control->Phase))
		{
			const ERoadNetLight* L = Signal.Phases[Control->Phase].Lights.Find(Movement);
			return L ? *L : ERoadNetLight::Red;
		}
		return ERoadNetLight::Red;
	case ERoadNetSignalMode::AllRed:
		return ERoadNetLight::Red;
	case ERoadNetSignalMode::FlashYellow:
		return ERoadNetLight::GreenYield;
	default:
		return Signal.GetLight(Movement, SimTime);
	}
}

void ARoadNetTrafficManager::SetSignalMode(FName SignalId, ERoadNetSignalMode Mode, int32 Phase)
{
	if (Mode == ERoadNetSignalMode::Program)
	{
		SignalControls.Remove(SignalId);
		return;
	}
	FSignalControl& Control = SignalControls.FindOrAdd(SignalId);
	Control.Mode = Mode;
	Control.Phase = Phase;
}

ERoadNetSignalMode ARoadNetTrafficManager::GetSignalMode(FName SignalId) const
{
	const FSignalControl* Control = SignalControls.Find(SignalId);
	return Control ? Control->Mode : ERoadNetSignalMode::Program;
}

bool ARoadNetTrafficManager::GetSignalLight(FName SignalId, FName Movement, ERoadNetLight& OutLight) const
{
	const FRoadNetSignal* Signal = Data.FindSignal(SignalId);
	if (Signal == nullptr) return false;
	OutLight = EvalSignal(*Signal, Movement);
	return true;
}

// -------------------------------------------------------------------------
// Graph
// -------------------------------------------------------------------------

void ARoadNetTrafficManager::BuildRuntimeGraph()
{
	EntryWaypoints.Reset();
	LaneWaypoints.Reset();
	TurnConflicts.Reset();
	TurnConflicts.SetNum(Data.Turns.Num());

	/* A turn's waypoints are junction waypoints pointing back at it — cars find the junctions (and their lights) this way. */
	for (int32 t = 0; t < Data.Turns.Num(); ++t)
	{
		for (int32 Wp : Data.Turns[t].Waypoints)
		{
			Data.Waypoints[Wp].Turn = t;
			Data.Waypoints[Wp].bJunction = true;
		}
	}

	int32 NumStopLines = 0;
	for (int32 i = 0; i < Data.Waypoints.Num(); ++i)
	{
		const FRoadNetWaypoint& W = Data.Waypoints[i];
		if (W.Next.Num() == 0) continue;
		if (W.Previous.Num() == 0) EntryWaypoints.Add(i);
		/* Scatter on lanes only, and not at a stop line (a car there could be past a red light). */
		const bool bStopLine = W.Next.ContainsByPredicate([this](int32 N) { return Data.Waypoints[N].bJunction; });
		if (!W.bJunction && !bStopLine) LaneWaypoints.Add(i);
		if (!W.bJunction && bStopLine) ++NumStopLines;
	}
	UE_LOG(LogRoadNet, Log, TEXT("[%s] Graph: %d waypoints, %d turns, %d stop lines, %d signals."), *GetName(),
		Data.Waypoints.Num(), Data.Turns.Num(), NumStopLines, Data.Signals.Num());

	/* Turn polylines including the stop line and the first waypoint after the junction. */
	TArray<TArray<FVector>> Paths;
	Paths.SetNum(Data.Turns.Num());
	for (int32 i = 0; i < Data.Turns.Num(); ++i)
	{
		const TArray<int32>& Wps = Data.Turns[i].Waypoints;
		if (Wps.Num() == 0) continue;
		auto Flat = [this](int32 Wp) { FVector P = Data.Waypoints[Wp].Location; P.Z = 0.0; return P; };
		if (Data.Waypoints[Wps[0]].Previous.Num() > 0) Paths[i].Add(Flat(Data.Waypoints[Wps[0]].Previous[0]));
		for (int32 Wp : Wps) Paths[i].Add(Flat(Wp));
		if (Data.Waypoints[Wps.Last()].Next.Num() > 0) Paths[i].Add(Flat(Data.Waypoints[Wps.Last()].Next[0]));
	}

	auto Crosses = [](const TArray<FVector>& A, const TArray<FVector>& B)
	{
		FVector Hit;
		for (int32 i = 1; i < A.Num(); ++i)
		{
			for (int32 j = 1; j < B.Num(); ++j)
			{
				if (FMath::SegmentIntersection2D(A[i - 1], A[i], B[j - 1], B[j], Hit)) return true;
			}
		}
		return false;
	};

	int32 NumPairs = 0;
	for (int32 a = 0; a < Data.Turns.Num(); ++a)
	{
		for (int32 b = a + 1; b < Data.Turns.Num(); ++b)
		{
			const FRoadNetTurn& TA = Data.Turns[a];
			const FRoadNetTurn& TB = Data.Turns[b];
			/* Same approach lane: plain car-following handles it. */
			if (TA.Junction != TB.Junction || TA.FromLane == TB.FromLane) continue;
			if (TA.ToLane == TB.ToLane || Crosses(Paths[a], Paths[b]))
			{
				TurnConflicts[a].Add(b);
				TurnConflicts[b].Add(a);
				++NumPairs;
			}
		}
	}
	UE_LOG(LogRoadNet, Verbose, TEXT("[%s] %d conflicting turn pairs."), *GetName(), NumPairs);
}

float ARoadNetTrafficManager::SegmentLength(int32 From, int32 To) const
{
	return FVector::Dist(Data.Waypoints[From].Location, Data.Waypoints[To].Location);
}

FVector ARoadNetTrafficManager::CarLocation(const FCar& Car) const
{
	const FVector A = Data.Waypoints[Car.Route[0]].Location;
	if (Car.Route.Num() < 2) return A;
	const float Len = SegmentLength(Car.Route[0], Car.Route[1]);
	const float Alpha = Len > KINDA_SMALL_NUMBER ? FMath::Clamp(Car.Dist / Len, 0.0f, 1.0f) : 1.0f;
	return FMath::Lerp(A, Data.Waypoints[Car.Route[1]].Location, Alpha);
}

FQuat ARoadNetTrafficManager::CarRotation(const FCar& Car) const
{
	const FQuat A = FRotator(0.0, Data.Waypoints[Car.Route[0]].Yaw, 0.0).Quaternion();
	if (Car.Route.Num() < 2) return A;
	const float Len = SegmentLength(Car.Route[0], Car.Route[1]);
	const float Alpha = Len > KINDA_SMALL_NUMBER ? FMath::Clamp(Car.Dist / Len, 0.0f, 1.0f) : 1.0f;
	return FQuat::Slerp(A, FRotator(0.0, Data.Waypoints[Car.Route[1]].Yaw, 0.0).Quaternion(), Alpha);
}

float ARoadNetTrafficManager::DistanceToRouteIndex(const FCar& Car, int32 Index) const
{
	float D = -Car.Dist;
	for (int32 k = 1; k <= Index && k < Car.Route.Num(); ++k) D += SegmentLength(Car.Route[k - 1], Car.Route[k]);
	return D;
}

void ARoadNetTrafficManager::ExtendRoute(FCar& Car, float Length)
{
	if (Car.Route.Num() == 0) return;
	float Ahead = DistanceToRouteIndex(Car, Car.Route.Num() - 1);
	while (Ahead < Length)
	{
		const TArray<int32>& Next = Data.Waypoints[Car.Route.Last()].Next;
		if (Next.Num() == 0) break;
		/* Forks are only at stop lines, so this picks straight / left / right at random. */
		const int32 Pick = Next[Rng.RandRange(0, Next.Num() - 1)];
		Ahead += SegmentLength(Car.Route.Last(), Pick);
		Car.Route.Add(Pick);
	}
}

// -------------------------------------------------------------------------
// Play
// -------------------------------------------------------------------------

void ARoadNetTrafficManager::BeginPlay()
{
	Super::BeginPlay();

	SimTime = 0.0f;
	ClockSeconds = StartHour * 3600.0f;
	SpawnCooldown = SpawnInterval;
	Cars.Reset();
	Rng.Initialize(RandomSeed != 0 ? RandomSeed : FMath::Rand());
	if (FallbackDriver == nullptr) FallbackDriver = NewObject<URoadNetDefaultDriver>(this, TEXT("FallbackDriver"), RF_Transient);

	if (GraphLines != nullptr)
	{
		if (bDrawWaypointsInGame) DrawGraph();
		else GraphLines->Flush();
	}

	if (Data.IsEmpty())
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] No drive data — press Load Json in the editor first."), *GetName());
		return;
	}
	/* Data saved by an older plugin misses fields driving needs (turn links, lanes, ...): re-read it for this Play. */
	if (Data.Version < FRoadNetDriveData::CurrentVersion)
	{
		FRoadNetDriveData Fresh;
		FString Error;
		if (RoadNetDriveParser::LoadFromFile(GetJsonPath(), Fresh, Error))
		{
			Data = MoveTemp(Fresh);
			Entries.Reset();
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] The saved drive data is from an older plugin version — re-read the json for this Play. "
				"Press Load Json in the editor and save the level to keep it."), *GetName());
		}
		else
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] The saved drive data is from an older plugin version and the json could not be re-read (%s) — "
				"signals / junctions may be ignored. Press Load Json."), *GetName(), *Error);
		}
	}
	BuildRuntimeGraph();
	if (Entries.Num() == 0) RefreshEntries();
	TargetVehicles = ComputeTargetVehicles();

	LoadedMeshes.Reset();
	LoadedTypes.Reset();
	for (const FRoadNetVehicleType& Type : VehicleTypes)
	{
		if (Type.Weight <= 0.0f) continue;
		FLoadedType L;
		L.SkeletalMesh = Type.SkeletalMesh.LoadSynchronous();
		if (L.SkeletalMesh == nullptr) L.StaticMesh = Type.StaticMesh.LoadSynchronous();
		if (L.SkeletalMesh == nullptr && L.StaticMesh == nullptr)
		{
			if (!Type.SkeletalMesh.IsNull() || !Type.StaticMesh.IsNull())
			{
				UE_LOG(LogRoadNet, Warning, TEXT("[%s] Vehicle type '%s' could not be loaded — skipped."), *GetName(),
					*(Type.SkeletalMesh.IsNull() ? Type.StaticMesh.ToString() : Type.SkeletalMesh.ToString()));
			}
			continue;
		}
		LoadedMeshes.Add(L.SkeletalMesh ? static_cast<UObject*>(L.SkeletalMesh) : static_cast<UObject*>(L.StaticMesh));
		L.MeshOffset = Type.MeshOffset;
		L.Weight = Type.Weight;
		L.bRandomColor = Type.bRandomColor;
		LoadedTypes.Add(L);
	}
	if (LoadedTypes.Num() == 0)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] No vehicle mesh could be loaded — cars are invisible (Reset Vehicle Defaults?)."), *GetName());
	}

	/* Start with the network already populated. */
	for (int32 Try = 0; Try < TargetVehicles * 20 && Cars.Num() < TargetVehicles && LaneWaypoints.Num() > 0; ++Try)
	{
		const int32 Wp = LaneWaypoints[Rng.RandRange(0, LaneWaypoints.Num() - 1)];
		TrySpawn(Wp, 0.5f * KmhToCms(Data.Waypoints[Wp].SpeedLimitKmh));
	}
	UE_LOG(LogRoadNet, Log, TEXT("[%s] Traffic started with %d / %d car(s), %d model(s)."), *GetName(), Cars.Num(), TargetVehicles, LoadedTypes.Num());
}

void ARoadNetTrafficManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (FCar& Car : Cars)
	{
		if (Car.Actor.IsValid()) Car.Actor->Destroy();
	}
	Cars.Reset();
	Super::EndPlay(EndPlayReason);
}

bool ARoadNetTrafficManager::IsSpawnClear(const FVector& MapLocation) const
{
	for (const FCar& Car : Cars)
	{
		if (FVector::DistSquared(CarLocation(Car), MapLocation) < FMath::Square(SpawnClearance)) return false;
	}
	return true;
}

bool ARoadNetTrafficManager::TrySpawn(int32 Waypoint, float StartSpeed)
{
	UWorld* World = GetWorld();
	if (World == nullptr || !Data.Waypoints.IsValidIndex(Waypoint) || Data.Waypoints[Waypoint].Next.Num() == 0) return false;
	if (!IsSpawnClear(Data.Waypoints[Waypoint].Location)) return false;

	FCar Car;
	Car.Route.Add(Waypoint);
	Car.Speed = StartSpeed;
	Car.State = StateFree;
	ExtendRoute(Car, 3000.0f);

	const FTransform& T = GetActorTransform();
	const FTransform SpawnTransform(T.GetRotation() * CarRotation(Car), T.TransformPosition(CarLocation(Car)));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARoadNetVehicle* Actor = World->SpawnActor<ARoadNetVehicle>(ARoadNetVehicle::StaticClass(), SpawnTransform, Params);
	if (Actor == nullptr) return false;

	/* Model by weight, colour from the palette. */
	float Total = 0.0f;
	for (const FLoadedType& L : LoadedTypes) Total += L.Weight;
	if (Total > 0.0f)
	{
		float Pick = Rng.FRandRange(0.0f, Total);
		const FLoadedType* Type = &LoadedTypes.Last();
		for (const FLoadedType& L : LoadedTypes)
		{
			Pick -= L.Weight;
			if (Pick <= 0.0f) { Type = &L; break; }
		}
		FLinearColor Paint;
		const bool bPaint = Type->bRandomColor && PaintColors.Num() > 0;
		if (bPaint) Paint = PaintColors[Rng.RandRange(0, PaintColors.Num() - 1)];
		Actor->SetupMesh(Type->SkeletalMesh, Type->StaticMesh, Type->MeshOffset, bPaint ? &Paint : nullptr, PaintSlotKeywords, PaintParameterNames);
	}
	Car.Length = Actor->GetMeshLength() > 100.0f ? Actor->GetMeshLength() : VehicleLength;

	/* The car's own brain: a copy, so per-car settings / state never leak into the template or other cars. */
	if (URoadNetDriver* Template = PickDriver()) Actor->Driver = DuplicateObject<URoadNetDriver>(Template, Actor);

	Actor->Tags = { RoadNetTag, FName(*(TEXT("RoadNet_") + SanitizeName(Data.Project))), VehicleTag };
	Actor->Speed = Car.Speed;
	Actor->State = Car.State;
	Car.Actor = Actor;
	Cars.Add(MoveTemp(Car));
	return true;
}

void ARoadNetTrafficManager::RemoveCar(int32 Index)
{
	if (Cars[Index].Actor.IsValid()) Cars[Index].Actor->Destroy();
	Cars.RemoveAtSwap(Index);
}

void ARoadNetTrafficManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Data.IsEmpty()) return;

	SimTime += DeltaSeconds;
	ClockSeconds = FMath::Fmod(ClockSeconds + DeltaSeconds * (bUseTimeOfDay ? TimeScale : 1.0f), 24.0f * 3600.0f);
	const int32 ClockMinutes = FMath::FloorToInt32(ClockSeconds / 60.0f);
	Clock = FString::Printf(TEXT("%02d:%02d"), ClockMinutes / 60, ClockMinutes % 60);
	TargetVehicles = ComputeTargetVehicles();

	/* Refill through a free entry, chosen by weight. Surplus cars are not removed — they drive out. */
	SpawnCooldown -= DeltaSeconds;
	if (Cars.Num() < TargetVehicles && SpawnCooldown <= 0.0f)
	{
		SpawnCooldown = SpawnAtEntry() ? SpawnInterval : 0.5f;
	}

	PlanCars(DeltaSeconds);
	MoveCars(DeltaSeconds);
	DrawSignals();
}

void ARoadNetTrafficManager::RefreshEntries()
{
	TMap<FName, float> OldWeights;
	for (const FRoadNetEntrySetting& E : Entries) OldWeights.Add(E.Lane, E.Weight);

	Entries.Reset();
	for (int32 Wp : EntryWaypoints)
	{
		FRoadNetEntrySetting& E = Entries.AddDefaulted_GetRef();
		E.Waypoint = Wp;
		E.Lane = Data.Waypoints[Wp].Lane;
		if (const float* W = OldWeights.Find(E.Lane)) E.Weight = *W;
	}
}

bool ARoadNetTrafficManager::SpawnAtEntry()
{
	/* Weighted draw without replacement, so a blocked entry falls through to the next pick. */
	TArray<const FRoadNetEntrySetting*> Candidates;
	float Total = 0.0f;
	for (const FRoadNetEntrySetting& E : Entries)
	{
		if (E.Weight > 0.0f && Data.Waypoints.IsValidIndex(E.Waypoint))
		{
			Candidates.Add(&E);
			Total += E.Weight;
		}
	}
	while (Candidates.Num() > 0 && Total > 0.0f)
	{
		float Pick = Rng.FRandRange(0.0f, Total);
		int32 Index = Candidates.Num() - 1;
		for (int32 i = 0; i < Candidates.Num(); ++i)
		{
			Pick -= Candidates[i]->Weight;
			if (Pick <= 0.0f) { Index = i; break; }
		}
		const int32 Wp = Candidates[Index]->Waypoint;
		if (TrySpawn(Wp, 0.6f * KmhToCms(Data.Waypoints[Wp].SpeedLimitKmh))) return true;
		Total -= Candidates[Index]->Weight;
		Candidates.RemoveAtSwap(Index);
	}
	return false;
}

int32 ARoadNetTrafficManager::ComputeTargetVehicles() const
{
	if (!bUseTimeOfDay || VehiclesPerHour.Num() == 0) return NumVehicles;
	const float Hour = ClockSeconds / 3600.0f;
	const int32 H0 = FMath::FloorToInt32(Hour) % VehiclesPerHour.Num();
	const int32 H1 = (H0 + 1) % VehiclesPerHour.Num();
	return FMath::RoundToInt32(FMath::Lerp(static_cast<float>(VehiclesPerHour[H0]), static_cast<float>(VehiclesPerHour[H1]), FMath::Frac(Hour)));
}

int32 ARoadNetTrafficManager::TurnPriority(int32 TurnIndex) const
{
	const FRoadNetTurn& Turn = Data.Turns[TurnIndex];
	if (!Turn.Signal.IsNone())
	{
		switch (GetTurnLight(TurnIndex))
		{
		case ERoadNetLight::Green:      return 2;
		case ERoadNetLight::GreenYield: return 1;
		default:                        return 0;
		}
	}
	/* Unsignalised: turning gives way to straight, left gives way to right. */
	if (Turn.Dir == TEXT("s")) return 2;
	if (Turn.Dir == TEXT("r")) return 1;
	return 0;
}

bool ARoadNetTrafficManager::IsTurnTaken(int32 CarIndex, int32 Turn) const
{
	for (int32 j = 0; j < Cars.Num(); ++j)
	{
		if (j == CarIndex) continue;
		for (const FCar::FReservation& R : Cars[j].Reservations)
		{
			if (TurnConflicts[Turn].Contains(R.Turn)) return true;
		}
	}
	return false;
}

float ARoadNetTrafficManager::ComputeExitRoom(const FCar& Car, int32 TurnStartIndex) const
{
	/* First lane waypoint after the junction. */
	int32 Exit = TurnStartIndex;
	while (Exit < Car.Route.Num() && Data.Waypoints[Car.Route[Exit]].bJunction) ++Exit;
	if (Exit >= Car.Route.Num()) return UE_BIG_NUMBER;

	/* Slow cars from the stop line up to ExitScan past the exit; the room ends at the rear of the nearest one. */
	const float StopLine = Car.Cum[TurnStartIndex - 1];
	const float ScanEnd = Car.Cum[Exit] + ExitScan;
	float Room = UE_BIG_NUMBER;
	for (int32 k = TurnStartIndex - 1; k < Car.Route.Num() && Car.Cum[k] < ScanEnd; ++k)
	{
		for (auto It = CarsAt.CreateConstKeyIterator(Car.Route[k]); It; ++It)
		{
			const FCar& Other = Cars[It.Value()];
			if (&Other == &Car || Other.Speed >= ExitSlowSpeed) continue;
			const float Pos = Car.Cum[k] + Other.Dist;
			if (Pos > StopLine) Room = FMath::Min(Room, Pos - 0.5f * Other.Length - Car.Cum[Exit]);
		}
	}
	return Room;
}

void ARoadNetTrafficManager::ScanAhead(int32 CarIndex)
{
	FCar& Car = Cars[CarIndex];
	const float V = Car.Speed;
	const float Lookahead = FMath::Max(6000.0f, V * V / (2.0f * LookaheadDeceleration) + 3000.0f);
	ExtendRoute(Car, Lookahead);

	Car.Cum.SetNumUninitialized(Car.Route.Num());
	Car.Cum[0] = -Car.Dist;
	for (int32 k = 1; k < Car.Route.Num(); ++k) Car.Cum[k] = Car.Cum[k - 1] + SegmentLength(Car.Route[k - 1], Car.Route[k]);

	/* Leader: the nearest car on a segment of this car's route (bumper to bumper). */
	Car.LeaderGap = UE_BIG_NUMBER;
	Car.LeaderSpeed = 0.0f;
	for (int32 k = 0; k < Car.Route.Num(); ++k)
	{
		for (auto It = CarsAt.CreateConstKeyIterator(Car.Route[k]); It; ++It)
		{
			if (It.Value() == CarIndex) continue;
			const FCar& Other = Cars[It.Value()];
			/* Same segment: only cars in front (ties broken by index so two cars never ignore each other). */
			if (k == 0 && (Other.Dist < Car.Dist || (Other.Dist == Car.Dist && It.Value() < CarIndex))) continue;
			/* At a fork the other car may have taken another branch — it only blocks while still near the fork. */
			const bool bSamePath = Other.Route.Num() < 2 || k + 1 >= Car.Route.Num() || Other.Route[1] == Car.Route[k + 1];
			if (!bSamePath && Other.Dist > Other.Length) continue;
			const float Gap = Car.Cum[k] + Other.Dist - 0.5f * (Car.Length + Other.Length);
			if (Gap < Car.LeaderGap)
			{
				Car.LeaderGap = Gap;
				Car.LeaderSpeed = Other.Speed;
			}
		}
	}

	/* Next junction: Route[k] is the stop line, Route[k + 1] the first waypoint of the turn. */
	Car.ApproachIndex = INDEX_NONE;
	Car.ApproachTurn = INDEX_NONE;
	Car.bFirstInLine = false;
	for (int32 k = 0; k + 1 < Car.Route.Num(); ++k)
	{
		const FRoadNetWaypoint& W = Data.Waypoints[Car.Route[k]];
		const FRoadNetWaypoint& WN = Data.Waypoints[Car.Route[k + 1]];
		if (W.bJunction || !WN.bJunction || WN.Turn == INDEX_NONE) continue;
		Car.ApproachIndex = k;
		Car.ApproachTurn = WN.Turn;
		Car.ApproachGap = Car.Cum[k] - 0.5f * Car.Length;
		Car.bFirstInLine = Car.LeaderGap >= Car.ApproachGap;
		break;
	}
}

FRoadNetPerception ARoadNetTrafficManager::Perceive(int32 CarIndex, float DeltaSeconds) const
{
	const FCar& Car = Cars[CarIndex];
	FRoadNetPerception P;
	P.Speed = Car.Speed;
	P.Length = Car.Length;
	P.DeltaSeconds = DeltaSeconds;

	/* Speed limits ahead, only where they change. */
	for (int32 k = 1; k < Car.Route.Num(); ++k)
	{
		const float Limit = KmhToCms(Data.Waypoints[Car.Route[k]].SpeedLimitKmh);
		if (P.SpeedLimits.Num() == 0 || P.SpeedLimits.Last().Y != Limit) P.SpeedLimits.Emplace(Car.Cum[k], Limit);
	}
	if (P.SpeedLimits.Num() == 0) P.SpeedLimits.Emplace(0.0f, KmhToCms(Data.Waypoints[Car.Route[0]].SpeedLimitKmh));

	P.LeaderGap = Car.LeaderGap;
	P.LeaderSpeed = Car.LeaderSpeed;

	const int32 Turn = Car.ApproachTurn;
	if (Turn == INDEX_NONE) return P;
	const FRoadNetTurn& T = Data.Turns[Turn];
	P.bJunctionAhead = true;
	P.Turn = Turn;
	P.TurnDir = T.Dir;
	P.Signal = T.Signal;
	P.Light = GetTurnLight(Turn);
	P.StopLineGap = Car.ApproachGap;
	P.bFirstInLine = Car.bFirstInLine;
	P.bReserved = Car.HasReserved(Turn);
	/* Only the first car in line meets the junction itself — skip the costlier checks for the queue behind it. */
	if (!Car.bFirstInLine) return P;

	P.bTurnTaken = IsTurnTaken(CarIndex, Turn);
	P.ExitRoom = ComputeExitRoom(Car, Car.ApproachIndex + 1);

	/* The soonest higher-priority conflicting car that has not committed yet. */
	const int32 Priority = TurnPriority(Turn);
	for (int32 j = 0; j < Cars.Num(); ++j)
	{
		const FCar& Other = Cars[j];
		if (j == CarIndex || !Other.bFirstInLine || Other.ApproachTurn == INDEX_NONE) continue;
		if (!TurnConflicts[Turn].Contains(Other.ApproachTurn) || Other.HasReserved(Other.ApproachTurn)) continue;
		if (TurnPriority(Other.ApproachTurn) <= Priority) continue;
		P.YieldEta = FMath::Min(P.YieldEta, FMath::Max(Other.ApproachGap, 0.0f) / FMath::Max(Other.Speed, 50.0f));
	}
	return P;
}

URoadNetDriver* ARoadNetTrafficManager::PickDriver()
{
	float Total = 0.0f;
	for (const URoadNetDriver* D : Drivers)
	{
		if (D != nullptr) Total += D->Weight;
	}
	if (Total <= 0.0f) return FallbackDriver;

	float Pick = Rng.FRandRange(0.0f, Total);
	URoadNetDriver* Chosen = FallbackDriver;
	for (URoadNetDriver* D : Drivers)
	{
		if (D == nullptr || D->Weight <= 0.0f) continue;
		Chosen = D;
		Pick -= D->Weight;
		if (Pick <= 0.0f) break;
	}
	return Chosen;
}

bool ARoadNetTrafficManager::GetPerception(const ARoadNetVehicle* Vehicle, FRoadNetPerception& OutPerception) const
{
	if (Vehicle == nullptr || !Cars.ContainsByPredicate([Vehicle](const FCar& C) { return C.Actor.Get() == Vehicle; })) return false;
	OutPerception = Vehicle->Perception;
	return true;
}

void ARoadNetTrafficManager::PlanCars(float DeltaSeconds)
{
	CarsAt.Reset();
	for (int32 i = 0; i < Cars.Num(); ++i) CarsAt.Add(Cars[i].Route[0], i);

	for (int32 i = 0; i < Cars.Num(); ++i) ScanAhead(i);

	/* Decisions run in order, so a reservation made here is seen by the cars after it in the same frame. */
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		FCar& Car = Cars[i];
		ARoadNetVehicle* Actor = Car.Actor.Get();
		if (Actor == nullptr) continue;
		if (Actor->Driver == nullptr) Actor->Driver = DuplicateObject<URoadNetDriver>(FallbackDriver, Actor);

		Actor->Perception = Perceive(i, DeltaSeconds);
		const FRoadNetDriveCommand Cmd = Actor->Driver->Drive(Actor->Perception);
		Car.Accel = Cmd.Acceleration;
		Car.State = Cmd.State;

		const int32 Turn = Car.ApproachTurn;
		if (Turn == INDEX_NONE) continue;
		if (Cmd.bReserveJunction && !Car.HasReserved(Turn))
		{
			Car.Reservations.AddDefaulted_GetRef().Turn = Turn;
		}
		else if (Cmd.bReleaseJunction)
		{
			Car.Reservations.RemoveAll([Turn](const FCar::FReservation& R) { return R.Turn == Turn && !R.bInside; });
		}
	}
}

void ARoadNetTrafficManager::MoveCars(float DeltaSeconds)
{
	const FTransform& T = GetActorTransform();
	for (int32 i = Cars.Num() - 1; i >= 0; --i)
	{
		FCar& Car = Cars[i];
		if (!Car.Actor.IsValid())
		{
			Cars.RemoveAtSwap(i);
			continue;
		}

		const float OldYaw = CarRotation(Car).Rotator().Yaw;
		Car.Speed = FMath::Max(0.0f, Car.Speed + Car.Accel * DeltaSeconds);
		const float Step = Car.Speed * DeltaSeconds;
		Car.Dist += Step;

		while (Car.Route.Num() >= 2)
		{
			const float Len = SegmentLength(Car.Route[0], Car.Route[1]);
			if (Car.Dist < Len) break;
			Car.Dist -= Len;
			Car.Route.RemoveAt(0, EAllowShrinking::No);

			const int32 TurnHere = Data.Waypoints[Car.Route[0]].Turn;
			for (FCar::FReservation& R : Car.Reservations)
			{
				if (TurnHere == R.Turn) R.bInside = true;
				else if (R.bInside && R.ExitDist < 0.0f) R.ExitDist = 0.0f;
			}
		}

		/* Release a turn once the whole car has left it. */
		for (int32 r = Car.Reservations.Num() - 1; r >= 0; --r)
		{
			FCar::FReservation& R = Car.Reservations[r];
			if (R.ExitDist < 0.0f) continue;
			R.ExitDist += Step;
			if (R.ExitDist >= Car.Length) Car.Reservations.RemoveAtSwap(r);
		}

		/* Reached a map exit. */
		if (Car.Route.Num() < 2)
		{
			RemoveCar(i);
			continue;
		}

		Car.StuckTime = Car.Speed < StandStill ? Car.StuckTime + DeltaSeconds : 0.0f;
		if (StuckTimeout > 0.0f && Car.StuckTime > StuckTimeout)
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] %s stood still for %.0f s (%s) — removed."),
				*GetName(), *Car.Actor->GetName(), Car.StuckTime, *Car.State.ToString());
			RemoveCar(i);
			continue;
		}

		ARoadNetVehicle* Actor = Car.Actor.Get();
		const FQuat Rotation = CarRotation(Car);
		Actor->SetActorLocationAndRotation(T.TransformPosition(CarLocation(Car)), T.GetRotation() * Rotation);
		Actor->UpdateWheels(Step, FRotator::NormalizeAxis(Rotation.Rotator().Yaw - OldYaw), DeltaSeconds);
		Actor->Speed = Car.Speed;
		Actor->State = Car.State;
	}
}

// -------------------------------------------------------------------------
// Edit → Export
// -------------------------------------------------------------------------

namespace
{
#if WITH_EDITOR
	/* Empty grouping actor (scene root only), optionally attached under Parent. */
	AActor* SpawnGroup(UWorld* World, AActor* Parent, const FTransform& Transform, const FString& Label, const TArray<FName>& GroupTags)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		AActor* Group = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (Group == nullptr) return nullptr;

		USceneComponent* Root = NewObject<USceneComponent>(Group, TEXT("Root"), RF_Transactional);
		Root->SetMobility(EComponentMobility::Static);
		Group->SetRootComponent(Root);
		Group->AddInstanceComponent(Root);
		Root->RegisterComponent();
		Group->SetActorTransform(Transform);

		Group->SetActorLabel(Label);
		Group->Tags = GroupTags;
		if (Parent != nullptr) Group->AttachToActor(Parent, FAttachmentTransformRules::KeepWorldTransform);
		else Group->SetFolderPath(TEXT("RoadNet"));
		return Group;
	}
#endif
}

TArray<ARoadNetDrivePath*> ARoadNetTrafficManager::GatherPaths() const
{
	TArray<ARoadNetDrivePath*> Out;
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ARoadNetDrivePath> It(World); It; ++It)
		{
			if (It->Manager == this) Out.Add(*It);
		}
	}
	return Out;
}

void ARoadNetTrafficManager::CreateEditableWaypoints()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr) return;
	if (Data.IsEmpty())
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Create: nothing loaded — pick DriveJsonFile and press Load Json first."), *GetName());
		return;
	}
	/* Data loaded by an older plugin version has no lanes[] — reload so every lane gets a path. */
	if (Data.Lanes.Num() == 0)
	{
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Create: loaded data has no lanes — reloading the json first."), *GetName());
		LoadJson();
		if (Data.IsEmpty()) return;
	}

	ClearEditableWaypoints();

	const FName ProjTag(*(TEXT("RoadNet_") + SanitizeName(Data.Project)));
	const FTransform& T = GetActorTransform();
	AActor* RootActor = SpawnGroup(World, nullptr, T, TEXT("RoadNetDrive_") + SanitizeName(Data.Project), { RoadNetDriveTag, ProjTag });
	if (RootActor == nullptr) return;
	AActor* LanesActor = SpawnGroup(World, RootActor, T, TEXT("Lanes"), { RoadNetDriveTag, ProjTag });
	AActor* TurnsActor = SpawnGroup(World, RootActor, T, TEXT("Turns"), { RoadNetDriveTag, ProjTag });

	int32 NumCreated = 0;
	auto SpawnPath = [&](const FString& Id, bool bTurn, const TArray<int32>& Waypoints, AActor* Parent)
	{
		if (Waypoints.Num() == 0) return;
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		const FTransform PathTransform(T.TransformPosition(Data.Waypoints[Waypoints[0]].Location));
		ARoadNetDrivePath* Path = World->SpawnActor<ARoadNetDrivePath>(ARoadNetDrivePath::StaticClass(), PathTransform, Params);
		if (Path == nullptr) return;
		Path->Init(this, Data.Project, Id, bTurn, Waypoints);
		Path->SetActorLabel(SanitizeName((bTurn ? TEXT("Turn_") : TEXT("Lane_")) + Id));
		Path->Tags = { RoadNetDriveTag, ProjTag };
		if (Parent != nullptr) Path->AttachToActor(Parent, FAttachmentTransformRules::KeepWorldTransform);
		++NumCreated;
	};
	for (const FRoadNetLane& Lane : Data.Lanes) SpawnPath(Lane.Id, false, Lane.Waypoints, LanesActor);
	for (const FRoadNetTurn& Turn : Data.Turns) SpawnPath(Turn.Id, true, Turn.Waypoints, TurnsActor);

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Created %d editable path(s) under %s."), *GetName(), NumCreated, *RootActor->GetActorLabel());
#endif
}

void ARoadNetTrafficManager::ClearEditableWaypoints()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr || Data.Project.IsEmpty()) return;

	const FName ProjTag(*(TEXT("RoadNet_") + SanitizeName(Data.Project)));
	TArray<AActor*> ToDelete;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (*It != this && It->Tags.Contains(RoadNetDriveTag) && It->Tags.Contains(ProjTag)) ToDelete.Add(*It);
	}
	for (AActor* A : ToDelete)
	{
		World->EditorDestroyActor(A, /*bShouldModifyLevel*/ true);
	}
	if (ToDelete.Num() > 0)
	{
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Removed %d editable path actor(s)."), *GetName(), ToDelete.Num());
	}
#endif
}

float ARoadNetTrafficManager::ComputeYaw(int32 Waypoint) const
{
	const FRoadNetWaypoint& W = Data.Waypoints[Waypoint];
	/* Neighbours on the same lane / turn only — at a fork the other branches must not bend the heading. */
	auto SameLane = [&](const TArray<int32>& Links)
	{
		for (int32 L : Links)
		{
			if (Data.Waypoints[L].Lane == W.Lane) return L;
		}
		return int32(INDEX_NONE);
	};
	const int32 Prev = SameLane(W.Previous);
	const int32 Next = SameLane(W.Next);
	const FVector A = Prev != INDEX_NONE ? Data.Waypoints[Prev].Location : W.Location;
	const FVector B = Next != INDEX_NONE ? Data.Waypoints[Next].Location : W.Location;
	if (FVector::Dist2D(A, B) < 1.0) return W.Yaw;
	return FMath::RadiansToDegrees(FMath::Atan2(B.Y - A.Y, B.X - A.X));
}

void ARoadNetTrafficManager::ApplyPathEdit(const ARoadNetDrivePath& Path)
{
	const FTransform& T = GetActorTransform();
	TSet<int32> Affected;
	for (int32 i = 0; i < Path.WaypointIds.Num(); ++i)
	{
		const int32 Id = Path.WaypointIds[i];
		if (!Data.Waypoints.IsValidIndex(Id)) continue;
		FRoadNetWaypoint& W = Data.Waypoints[Id];
		FVector Map = T.InverseTransformPosition(Path.GetPointLocation(i));
		Map.Z = W.Location.Z;
		if (Map.Equals(W.Location, 0.05)) continue;

		W.Location = Map;
		MovedWaypoints.Add(Id);
		Affected.Add(Id);
		Affected.Append(W.Next);
		Affected.Append(W.Previous);
	}
	if (Affected.Num() == 0) return;

	for (int32 Id : Affected)
	{
		const float Yaw = ComputeYaw(Id);
		if (!FMath::IsNearlyEqual(Yaw, Data.Waypoints[Id].Yaw, 0.005f))
		{
			Data.Waypoints[Id].Yaw = Yaw;
			YawWaypoints.Add(Id);
		}
	}
	PendingEdits = MovedWaypoints.Num();
	DrawGraph();
}

void ARoadNetTrafficManager::ExportJson()
{
	if (Data.SourceFile.IsEmpty() || !FPaths::FileExists(Data.SourceFile))
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Export: source json '%s' not found — Load Json again."), *GetName(), *Data.SourceFile);
		return;
	}
	if (MovedWaypoints.Num() == 0 && YawWaypoints.Num() == 0)
	{
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Export: no waypoint was moved — nothing to write."), *GetName());
		return;
	}

	Modify();
	FRoadNetDriveEdits Edits;
	Edits.Locations = MovedWaypoints;
	Edits.Yaws = YawWaypoints;

	/* s_cm runs along each lane / turn from its first waypoint's value; redo it where something moved. */
	auto RedoDistances = [&](const TArray<int32>& Wps)
	{
		if (!Wps.ContainsByPredicate([this](int32 Id) { return MovedWaypoints.Contains(Id); })) return false;
		for (int32 k = 1; k < Wps.Num(); ++k)
		{
			Data.Waypoints[Wps[k]].SCm = Data.Waypoints[Wps[k - 1]].SCm + SegmentLength(Wps[k - 1], Wps[k]);
			Edits.Distances.Add(Wps[k]);
		}
		return true;
	};
	for (int32 i = 0; i < Data.Lanes.Num(); ++i)
	{
		if (RedoDistances(Data.Lanes[i].Waypoints)) Edits.LaneLengths.Add(i);
	}
	for (const FRoadNetTurn& Turn : Data.Turns) RedoDistances(Turn.Waypoints);

	FString Target = ExportJsonFile.FilePath;
	if (Target.IsEmpty())
	{
		Target = Data.SourceFile;
	}
	else if (FPaths::IsRelative(Target))
	{
		Target = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Target);
	}
	if (FPaths::IsSamePath(Target, Data.SourceFile))
	{
		const FString Backup = Data.SourceFile + TEXT(".bak");
		IFileManager::Get().Copy(*Backup, *Data.SourceFile, /*Replace*/ true);
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Export: backup written to %s"), *GetName(), *Backup);
	}

	FString Error;
	if (!RoadNetDriveParser::WriteEdits(Data.SourceFile, Target, Data, Edits, Error))
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Export failed: %s"), *GetName(), *Error);
		return;
	}

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Exported %d moved waypoint(s) (%d yaw, %d s_cm, %d lane length) to %s"), *GetName(),
		Edits.Locations.Num(), Edits.Yaws.Num(), Edits.Distances.Num(), Edits.LaneLengths.Num(), *Target);
	Data.SourceFile = Target;
	MovedWaypoints.Reset();
	YawWaypoints.Reset();
	PendingEdits = 0;
}
