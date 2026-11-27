// Copyright KopherBit. All Rights Reserved.

#include "RoadNetSignalConsole.h"
#include "CloneRoadNetModule.h"
#include "RoadNetAssetUtils.h"
#include "RoadNetTrafficLight.h"
#include "RoadNetTrafficManager.h"
#include "Components/SceneComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "EngineUtils.h"

namespace
{
	const TCHAR* FacilityFormat = TEXT("roadnet-ue5-facility");
	const FName RoadNetTag = TEXT("RoadNet");
	const FName TrafficLightTag = TEXT("TrafficLight");

	using RoadNetAssetUtils::SanitizeName;

	TCHAR LightLetter(ERoadNetLight L)
	{
		switch (L)
		{
		case ERoadNetLight::Green: return TEXT('G');
		case ERoadNetLight::GreenYield: return TEXT('g');
		case ERoadNetLight::Yellow: return TEXT('y');
		default: return TEXT('r');
		}
	}
}

ARoadNetSignalConsole::ARoadNetSignalConsole()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

ARoadNetTrafficManager* ARoadNetSignalConsole::ResolveManager()
{
	if (TrafficManager == nullptr && GetWorld() != nullptr)
	{
		TActorIterator<ARoadNetTrafficManager> It(GetWorld());
		if (It) TrafficManager = *It;
	}
	return TrafficManager;
}

FName ARoadNetSignalConsole::ProjectTag() const
{
	return FName(*(TEXT("RoadNet_") + SanitizeName(Project)));
}

void ARoadNetSignalConsole::LoadJson()
{
	FString Path = FacilityJsonFile.FilePath;
	if (FPaths::IsRelative(Path)) Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Path);

	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Load Json failed: cannot read '%s'."), *GetName(), *Path);
		return;
	}
	FString Format;
	Root->TryGetStringField(TEXT("format"), Format);
	if (Format != FacilityFormat)
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Load Json failed: format is '%s', expected '%s'."), *GetName(), *Format, FacilityFormat);
		return;
	}

	TArray<FRoadNetSignalPole> NewPoles;
	const TArray<TSharedPtr<FJsonValue>>* PoleArr = nullptr;
	if (Root->TryGetArrayField(TEXT("signal_poles"), PoleArr))
	{
		for (const TSharedPtr<FJsonValue>& Entry : *PoleArr)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;

			FRoadNetSignalPole P;
			(*Obj)->TryGetStringField(TEXT("id"), P.Id);
			const TArray<TSharedPtr<FJsonValue>>* Pos = nullptr;
			if (!(*Obj)->TryGetArrayField(TEXT("position_cm"), Pos) || Pos->Num() < 2) continue;
			P.Position = FVector((*Pos)[0]->AsNumber(), (*Pos)[1]->AsNumber(), Pos->Num() > 2 ? (*Pos)[2]->AsNumber() : 0.0);
			double Yaw = 0.0;
			(*Obj)->TryGetNumberField(TEXT("yaw"), Yaw);
			P.Yaw = Yaw;
			FString Signal;
			(*Obj)->TryGetStringField(TEXT("signal"), Signal);
			P.Signal = Signal.IsEmpty() ? NAME_None : FName(*Signal);
			(*Obj)->TryGetStringField(TEXT("roads"), P.Roads);

			const TSharedPtr<FJsonObject>* Approach = nullptr;
			if ((*Obj)->TryGetObjectField(TEXT("approach"), Approach))
			{
				FString Edge;
				if ((*Approach)->TryGetStringField(TEXT("sumo_edge"), Edge) && !Edge.IsEmpty()) P.ApproachEdge = FName(*Edge);
				const TArray<TSharedPtr<FJsonValue>>* Movs = nullptr;
				if ((*Approach)->TryGetArrayField(TEXT("movements"), Movs))
				{
					for (const TSharedPtr<FJsonValue>& M : *Movs) P.Movements.Add(FName(*M->AsString()));
				}
			}

			/* Vehicle heads per slot (pedestrian heads are not built yet). */
			const TArray<TSharedPtr<FJsonValue>>* Heads = nullptr;
			if ((*Obj)->TryGetArrayField(TEXT("heads"), Heads))
			{
				P.LongHeads = 0;
				P.NearHeads = 0;
				for (const TSharedPtr<FJsonValue>& H : *Heads)
				{
					const TSharedPtr<FJsonObject>* HObj = nullptr;
					if (!H.IsValid() || !H->TryGetObject(HObj)) continue;
					FString Slot, Type;
					(*HObj)->TryGetStringField(TEXT("slot"), Slot);
					(*HObj)->TryGetStringField(TEXT("type"), Type);
					double Count = 1.0;
					(*HObj)->TryGetNumberField(TEXT("count"), Count);
					if (Type != TEXT("vehicle")) continue;
					(Slot == TEXT("near") ? P.NearHeads : P.LongHeads) += static_cast<int32>(Count);
				}
			}
			NewPoles.Add(MoveTemp(P));
		}
	}

	Modify();
	Root->TryGetStringField(TEXT("project"), Project);
	Poles = MoveTemp(NewPoles);
	RefreshJunctions();

	int32 NoApproach = 0;
	for (const FRoadNetSignalPole& P : Poles)
	{
		if (P.Movements.Num() == 0)
		{
			++NoApproach;
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Pole %s (%s) has no approach — set its Long Movements by hand after Generate."),
				*GetName(), *P.Id, *P.Signal.ToString());
		}
	}
	UE_LOG(LogRoadNet, Log, TEXT("[%s] Loaded '%s': %d signal poles at %d junctions (%d without approach)."),
		*GetName(), *Project, Poles.Num(), Junctions.Num(), NoApproach);
}

void ARoadNetSignalConsole::RefreshJunctions()
{
	TArray<FName> Signals;
	for (const FRoadNetSignalPole& P : Poles)
	{
		if (!P.Signal.IsNone()) Signals.AddUnique(P.Signal);
	}
	const ARoadNetTrafficManager* Manager = ResolveManager();
	if (Manager)
	{
		for (const FRoadNetSignal& S : Manager->GetDriveData().Signals) Signals.AddUnique(S.Id);
	}
	Signals.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });

	TArray<FRoadNetJunctionControl> NewRows;
	for (const FName& Signal : Signals)
	{
		FRoadNetJunctionControl Row;
		if (const FRoadNetJunctionControl* Old = Junctions.FindByPredicate([&](const FRoadNetJunctionControl& J) { return J.Signal == Signal; }))
		{
			Row = *Old;
		}
		Row.Signal = Signal;
		const FRoadNetSignal* S = Manager ? Manager->GetDriveData().FindSignal(Signal) : nullptr;
		Row.NumPhases = S ? S->Phases.Num() : 0;
		Row.NumPoles = Poles.FilterByPredicate([&](const FRoadNetSignalPole& P) { return P.Signal == Signal; }).Num();
		if (S == nullptr && Manager)
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Signal %s is not in the TrafficManager's drive.json — its lights cannot follow it."), *GetName(), *Signal.ToString());
		}
		NewRows.Add(Row);
	}
	Junctions = MoveTemp(NewRows);
}

void ARoadNetSignalConsole::SetJunctionMode(FName Signal, ERoadNetSignalMode Mode, int32 Phase)
{
	FRoadNetJunctionControl* Row = Junctions.FindByPredicate([&](const FRoadNetJunctionControl& J) { return J.Signal == Signal; });
	if (Row == nullptr)
	{
		Row = &Junctions.AddDefaulted_GetRef();
		Row->Signal = Signal;
	}
	Row->Mode = Mode;
	Row->Phase = Phase;
	if (ARoadNetTrafficManager* Manager = ResolveManager()) Manager->SetSignalMode(Signal, Mode, Phase);
}

void ARoadNetSignalConsole::ResetAllToProgram()
{
	Modify();
	for (FRoadNetJunctionControl& J : Junctions) SetJunctionMode(J.Signal, ERoadNetSignalMode::Program, 0);
}

void ARoadNetSignalConsole::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	/* Push the panel every frame so edits made in the Details (Simulate) apply at once. */
	if (ARoadNetTrafficManager* Manager = ResolveManager())
	{
		for (const FRoadNetJunctionControl& J : Junctions) Manager->SetSignalMode(J.Signal, J.Mode, J.Phase);
	}
}

void ARoadNetSignalConsole::LogSignalPhases()
{
	const ARoadNetTrafficManager* Manager = ResolveManager();
	if (Manager == nullptr || Manager->GetDriveData().Signals.Num() == 0)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] No traffic manager with loaded signals (Load Json on the RoadNetTrafficManager first)."), *GetName());
		return;
	}
	for (const FRoadNetSignal& S : Manager->GetDriveData().Signals)
	{
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Signal %s — cycle %.0f s, offset %.0f s:"), *GetName(), *S.Id.ToString(), S.CycleLength(), S.Offset);
		for (int32 i = 0; i < S.Phases.Num(); ++i)
		{
			TArray<FString> Parts;
			for (const TPair<FName, ERoadNetLight>& L : S.Phases[i].Lights)
			{
				Parts.Add(FString::Printf(TEXT("%s=%c"), *L.Key.ToString(), LightLetter(L.Value)));
			}
			Parts.Sort();
			UE_LOG(LogRoadNet, Log, TEXT("    phase %d (%.0f s): %s"), i, S.Phases[i].Duration, *FString::Join(Parts, TEXT("  ")));
		}
	}
}

void ARoadNetSignalConsole::ClearGeneratedActors()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr || Project.IsEmpty()) return;
	const FName Tag = ProjectTag();
	TArray<AActor*> ToDelete;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (*It != this && It->Tags.Contains(RoadNetTag) && It->Tags.Contains(Tag) && It->Tags.Contains(TrafficLightTag)) ToDelete.Add(*It);
	}
	for (AActor* A : ToDelete) World->EditorDestroyActor(A, /*bShouldModifyLevel*/ true);
	if (ToDelete.Num() > 0)
	{
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Removed %d generated traffic light actor(s) of '%s'."), *GetName(), ToDelete.Num(), *Project);
	}
#endif
}

void ARoadNetSignalConsole::GenerateTrafficLights()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr) return;
	if (Poles.Num() == 0)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Generate: nothing loaded — pick FacilityJsonFile and press Load Json first."), *GetName());
		return;
	}

	ARoadNetTrafficManager* Manager = ResolveManager();
	const bool bDrive = Manager && Manager->GetDriveData().Turns.Num() > 0;
	if (!bDrive)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Generate: no TrafficManager with a loaded drive.json — arms are not aimed."), *GetName());
	}
	RefreshJunctions();
	ClearGeneratedActors();

	const FName ProjTag = ProjectTag();
	AActor* RootActor = RoadNetAssetUtils::SpawnGroupActor(World, nullptr, GetActorTransform(),
		TEXT("RoadNet_") + SanitizeName(Project) + TEXT("_Signals"), { RoadNetTag, ProjTag, TrafficLightTag });
	if (RootActor == nullptr) return;

	TMap<FName, AActor*> SignalGroups;
	int32 NumCreated = 0;

	for (const FRoadNetSignalPole& P : Poles)
	{
		const FName GroupName = P.Signal.IsNone() ? FName(TEXT("NoSignal")) : P.Signal;
		AActor*& Group = SignalGroups.FindOrAdd(GroupName);
		if (Group == nullptr)
		{
			Group = RoadNetAssetUtils::SpawnGroupActor(World, RootActor, GetActorTransform(), GroupName.ToString(), { RoadNetTag, ProjTag, TrafficLightTag, GroupName });
		}

		const FTransform MapTransform(FRotator(0.0, P.Yaw, 0.0), P.Position);
		const FTransform WorldTransform = MapTransform * GetActorTransform();

		ARoadNetTrafficLight* Light = World->SpawnActorDeferred<ARoadNetTrafficLight>(ARoadNetTrafficLight::StaticClass(), WorldTransform);
		if (Light == nullptr) continue;
		Light->SetFlags(RF_Transactional);

		Light->Source = ERoadNetLightSource::Signal;
		Light->TrafficManager = Manager;
		Light->SignalId = P.Signal;
		Light->LongMovements = P.Movements;
		Light->PoleId = P.Id;
		Light->PoleHeight = PoleHeight;
		Light->ArmLength = P.LongHeads > 0 ? ArmLength : 0.0f;
		Light->ArmHeight = ArmHeight;
		Light->LongHeadCount = FMath::Clamp(P.LongHeads, 1, 2);
		Light->bNearHead = false; /* Only the arm heads are generated. */

		/* Poles stand beside the right edge of a lane: the arm reaches straight across the nearest lane. */
		if (bDrive)
		{
			const FRoadNetWaypoint* Closest = nullptr;
			double ClosestDist = TNumericLimits<double>::Max();
			for (const FRoadNetWaypoint& W : Manager->GetDriveData().Waypoints)
			{
				if (W.bJunction) continue;
				const double D = FVector::DistSquared2D(W.Location, P.Position);
				if (D < ClosestDist) { ClosestDist = D; Closest = &W; }
			}
			if (Closest)
			{
				/* Pole on the lane's right edge -> the lane is at travel yaw - 90 from the pole (and the other way round). */
				const FVector Right = FRotator(0.0, Closest->Yaw + 90.0, 0.0).Vector();
				const bool bPoleOnRight = FVector::DotProduct(P.Position - Closest->Location, Right) > 0.0;
				Light->ArmYaw = FRotator::NormalizeAxis(Closest->Yaw + (bPoleOnRight ? -90.0 : 90.0) - P.Yaw);
			}
		}

		Light->FinishSpawning(WorldTransform);
		Light->SetActorLabel(TEXT("Signal_") + SanitizeName(P.Id));
		Light->Tags = { RoadNetTag, ProjTag, TrafficLightTag, GroupName, FName(*P.Id) };
		Light->AttachToActor(Group, FAttachmentTransformRules::KeepWorldTransform);
		++NumCreated;
	}

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Generated %d traffic light(s) for '%s' ."), *GetName(), NumCreated, *Project);
#else
	UE_LOG(LogRoadNet, Warning, TEXT("[%s] GenerateTrafficLights is editor-only."), *GetName());
#endif
}
