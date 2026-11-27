// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/EngineTypes.h"
#include "RoadNetDriveTypes.h"
#include "RoadNetSignalConsole.generated.h"

class ARoadNetTrafficManager;
class ARoadNetTrafficLight;

/** One signal pole of a *.facility.ue5.json (signal_poles[]). */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetSignalPole
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Id;

	/** Foot of the pole (map space cm). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FVector Position = FVector::ZeroVector;

	/** UE yaw the long heads face. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float Yaw = 0.0f;

	/** signals[].id of the drive.json. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Signal;

	/** SUMO edge of the approach the long heads serve (None = unknown). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName ApproachEdge;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FName> Movements;

	/** Vehicle heads on the arm / on the pole. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 LongHeads = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 NearHeads = 1;

	/** Road names (for reference). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Roads;
};

/** Run mode of one junction's signal — the control panel row. */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetJunctionControl
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Signal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	ERoadNetSignalMode Mode = ERoadNetSignalMode::Program;

	/** Phase index for HoldPhase (Log Signal Phases lists them). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0", EditCondition = "Mode == ERoadNetSignalMode::HoldPhase"))
	int32 Phase = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 NumPhases = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 NumPoles = 0;
};

/**
 * Imports the signal poles of a RoadNet Studio facility export (*.facility.ue5.json), generates one
 * RoadNetTrafficLight per pole, and is the control panel of the junction signals.
 *
 * 1. Load Json                → read the poles; Junctions lists every signal.
 * 2. Generate Traffic Lights  → one light per pole under RoadNet → RoadNet_<Project>_Signals → <signal>.
 *                               Only the arm (long) heads are generated; the arm reaches across the nearest lane
 *                               (needs the TrafficManager with its drive.json loaded).
 * 3. Play                     → the lights follow the TrafficManager; change a junction's Mode (Simulate / Details,
 *                               or SetJunctionMode from Blueprint) and the cars and the lights follow at once.
 *
 * The timing lives in the TrafficManager (drive.json signals[]); this console only switches modes.
 */
UCLASS(BlueprintType, hidecategories = (Rendering, Physics, Collision, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetSignalConsole : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetSignalConsole();

	// ---------------------------------------------------------------------
	// Source
	// ---------------------------------------------------------------------

	/** RoadNet Studio facility export (*.facility.ue5.json). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Source", meta = (FilePathFilter = "json"))
	FFilePath FacilityJsonFile;

	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Source")
	void LoadJson();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Source")
	FString Project;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Source")
	TArray<FRoadNetSignalPole> Poles;

	/** Traffic manager that runs the signals (drive.json). Empty = the first one in the level. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Source")
	TObjectPtr<ARoadNetTrafficManager> TrafficManager;

	// ---------------------------------------------------------------------
	// Control panel
	// ---------------------------------------------------------------------

	/** One row per junction signal. Change Mode / Phase while playing to switch the signal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Control", meta = (TitleProperty = "Signal"))
	TArray<FRoadNetJunctionControl> Junctions;

	/** Switch a junction's signal (Program / HoldPhase / AllRed / FlashYellow). */
	UFUNCTION(BlueprintCallable, Category = "RoadNet|Control")
	void SetJunctionMode(FName Signal, ERoadNetSignalMode Mode, int32 Phase = 0);

	/** Put every junction back on its programme. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Control")
	void ResetAllToProgram();

	/** Write every signal's phases (index, duration, lights) to the Output Log. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Control")
	void LogSignalPhases();

	// ---------------------------------------------------------------------
	// Generate
	// ---------------------------------------------------------------------

	/** Settings of the generated lights. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Generate", meta = (ClampMin = "100.0"))
	float PoleHeight = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Generate", meta = (ClampMin = "0.0"))
	float ArmLength = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Generate", meta = (ClampMin = "100.0"))
	float ArmHeight = 550.0f;

	/** Spawn one RoadNetTrafficLight per pole (replaces the lights generated before for this project). */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Generate")
	void GenerateTrafficLights();

	/** Delete the generated lights of this project. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Generate")
	void ClearGeneratedActors();

protected:
	virtual void Tick(float DeltaSeconds) override;

private:
	ARoadNetTrafficManager* ResolveManager();

	/** Rebuild Junctions from Poles (+ the manager's signals), keeping the modes already set. */
	void RefreshJunctions();

	FName ProjectTag() const;
};
