// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/EngineTypes.h"
#include "Math/RandomStream.h"
#include "RoadNetDriveTypes.h"
#include "RoadNetDriver.h"
#include "RoadNetTrafficManager.generated.h"

class ULineBatchComponent;
class USkeletalMesh;
class UStaticMesh;
class ARoadNetVehicle;
class ARoadNetDrivePath;

/**
 * Simple traffic on the waypoint graph of a RoadNet Studio drive export (*.drive.ue5.json).
 *
 * 1. Load Json (editor) → the graph is stored with the level and drawn in the viewport.
 * 2. Play              → NumVehicles cars are scattered over the network. A car leaving the map (a waypoint without
 *                        next) is removed and a new one enters at a free entry (a waypoint without previous).
 *
 * 3. Create Editable Waypoints → one RoadNetDrivePath per lane / turn; drag points to fine-tune them (move only).
 *                               The data follows live; Export Json writes location / yaw / s_cm back.
 *
 * Hybrid control: this actor is the world — it spawns / removes cars, picks routes (random at every fork), runs the
 * signals, finds the car in front and keeps the junction reservations. Every frame it hands each car a
 * FRoadNetPerception; the car's own URoadNetDriver answers with an acceleration (and junction claims), then the car is
 * moved kinematically along the waypoints. No lane changes (see readme.txt).
 *
 * Keep this actor at the same transform as the RoadNetSurfaceImporter (the world origin) so cars sit on the roads.
 */
UCLASS(BlueprintType, hidecategories = (Rendering, Physics, Collision, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetTrafficManager : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetTrafficManager();

	// ---------------------------------------------------------------------
	// Source
	// ---------------------------------------------------------------------

	/** RoadNet Studio drive export (*.drive.ue5.json). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Source", meta = (FilePathFilter = "json"))
	FFilePath DriveJsonFile;

	/** (Re)read DriveJsonFile. The data is kept with the level, so Play does not need the file. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Source")
	void LoadJson();

	/** What the last Load Json read. */
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Source")
	FString Summary;

	// ---------------------------------------------------------------------
	// Traffic
	// ---------------------------------------------------------------------

	/** Cars kept on the map (when bUseTimeOfDay is off). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (ClampMin = "0", ClampMax = "200"))
	int32 NumVehicles = 5;

	/** Spawn weight per map entry (filled by Load Json; weights are kept per lane across reloads). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (EditFixedSize, TitleProperty = "{Lane}  x{Weight}"))
	TArray<FRoadNetEntrySetting> Entries;

	/** Follow VehiclesPerHour on a simulated clock instead of NumVehicles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic")
	bool bUseTimeOfDay = false;

	/** Clock time when Play starts (hours, 8.5 = 08:30). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (EditCondition = "bUseTimeOfDay", ClampMin = "0.0", ClampMax = "24.0"))
	float StartHour = 8.0f;

	/** Simulated seconds per real second (60 = one minute per second). Cars always drive in real time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (EditCondition = "bUseTimeOfDay", ClampMin = "0.0"))
	float TimeScale = 60.0f;

	/** Cars on the map at each hour [0..23]; values between full hours are interpolated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (EditCondition = "bUseTimeOfDay", EditFixedSize))
	TArray<int32> VehiclesPerHour;

	/** Simulated clock (while playing). */
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Traffic")
	FString Clock;

	/** Cars the traffic is aiming for right now. Extra cars are not removed — they leave through the exits. */
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Traffic")
	int32 TargetVehicles = 0;

	/** Minimum seconds between two cars entering the map. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (ClampMin = "0.0"))
	float SpawnInterval = 2.0f;

	/** A car is only spawned where no other car is closer than this (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (ClampMin = "0.0"))
	float SpawnClearance = 2000.0f;

	/** A car that has not moved for this long (s) is removed — a safety valve against deadlocks. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic", meta = (ClampMin = "0.0"))
	float StuckTimeout = 60.0f;

	/** Random seed for spawns and route choices. 0 = different every Play. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Traffic")
	int32 RandomSeed = 0;

	// ---------------------------------------------------------------------
	// Vehicle
	// ---------------------------------------------------------------------

	/** Car models; each new car picks one by weight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Vehicle", meta = (TitleProperty = "SkeletalMesh"))
	TArray<FRoadNetVehicleType> VehicleTypes;

	/** Body colours for bRandomColor models (repeat a colour to make it more common). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Vehicle")
	TArray<FLinearColor> PaintColors;

	/** Material slots whose material name contains one of these get the paint colour (CARLA: CarExterior, BodyWork). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Vehicle")
	TArray<FString> PaintSlotKeywords;

	/** Vector parameters set to the paint colour (CARLA's M_CarExterior_Master uses "Base Color"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Vehicle")
	TArray<FName> PaintParameterNames;

	/** Length used for gaps when a model has no mesh bounds (cm). Otherwise each car uses its own mesh length. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Vehicle", meta = (ClampMin = "100.0"))
	float VehicleLength = 480.0f;

	/** Restore the default car models, colours and paint settings. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Vehicle")
	void ResetVehicleDefaults();

	// ---------------------------------------------------------------------
	// Driving (hybrid: this actor is the world, every car has its own driver)
	// ---------------------------------------------------------------------

	/** Driver types. Each new car gets its own copy of one, picked by Weight; the copy is the car's Driver (editable
	    per car while playing). Add another entry (Default Driver with other settings, or a Blueprint subclass of
	    RoadNetDriver) for cars that drive differently. */
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadOnly, Category = "RoadNet|Driving")
	TArray<TObjectPtr<URoadNetDriver>> Drivers;

	/** The perception of Vehicle this frame (what its driver is given). False if it is not one of this manager's cars. */
	UFUNCTION(BlueprintCallable, Category = "RoadNet|Driving")
	bool GetPerception(const ARoadNetVehicle* Vehicle, FRoadNetPerception& OutPerception) const;

	// ---------------------------------------------------------------------
	// Edit (fine-tune waypoints) → Export
	// ---------------------------------------------------------------------

	/** Spawn one editable RoadNetDrivePath per lane and junction turn (replaces the existing ones). Editor-only. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Edit")
	void CreateEditableWaypoints();

	/** Delete the editable paths of this manager. The waypoint data keeps the edits. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Edit")
	void ClearEditableWaypoints();

	/** Where Export Json writes. Empty = overwrite the loaded file (a .bak copy is made first). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Edit", meta = (FilePathFilter = "json"))
	FFilePath ExportJsonFile;

	/** Write moved waypoints (location, yaw, s_cm and lane length_cm) back into the json. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Edit")
	void ExportJson();

	/** Waypoints moved since the last Load / Export. */
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Edit")
	int32 PendingEdits = 0;

	const FRoadNetDriveData& GetDriveData() const { return Data; }

	/** Called by a RoadNetDrivePath after an edit: take over its point locations and redraw. */
	void ApplyPathEdit(const ARoadNetDrivePath& Path);

	// ---------------------------------------------------------------------
	// Debug
	// ---------------------------------------------------------------------

	/** Draw the waypoint graph (lanes blue, junction turns purple, entries green, exits red). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Debug")
	bool bDrawWaypoints = true;

	/** Keep drawing the waypoint graph while playing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Debug")
	bool bDrawWaypointsInGame = false;

	/** While playing, colour the start of every signalised turn with its current light. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Debug")
	bool bDrawSignals = true;

	/** Redraw the waypoint graph. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Debug")
	void RedrawDebug();

	/** Current light of a turn's movement (Green when the turn is unsignalised). */
	ERoadNetLight GetTurnLight(int32 TurnIndex) const;

	/** Current light of Movement ("<from edge>><to edge>") of the signal SignalId (signals[].id of the drive.json).
	    False when the signal is not loaded. Movements the signal does not list are Red. */
	UFUNCTION(BlueprintCallable, Category = "RoadNet|Signals")
	bool GetSignalLight(FName SignalId, FName Movement, ERoadNetLight& OutLight) const;

	/** Run signal SignalId in Mode (Phase = the phase index for HoldPhase). Cars and traffic lights follow at once. */
	UFUNCTION(BlueprintCallable, Category = "RoadNet|Signals")
	void SetSignalMode(FName SignalId, ERoadNetSignalMode Mode, int32 Phase = 0);

	UFUNCTION(BlueprintCallable, Category = "RoadNet|Signals")
	ERoadNetSignalMode GetSignalMode(FName SignalId) const;

	/** Simulation time the signals run on (s since Play). */
	UFUNCTION(BlueprintCallable, Category = "RoadNet|Signals")
	float GetSimTime() const { return SimTime; }

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	FRoadNetDriveData Data;

	/** Signals not run by their programme (set by SetSignalMode). */
	struct FSignalControl
	{
		ERoadNetSignalMode Mode = ERoadNetSignalMode::Program;
		int32 Phase = 0;
	};
	TMap<FName, FSignalControl> SignalControls;

	/** Light of Movement under the signal's current mode. */
	ERoadNetLight EvalSignal(const FRoadNetSignal& Signal, FName Movement) const;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Debug")
	TObjectPtr<ULineBatchComponent> GraphLines;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Debug")
	TObjectPtr<ULineBatchComponent> SignalLines;

	/** Meshes of VehicleTypes loaded for Play (kept referenced). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> LoadedMeshes;

	struct FLoadedType
	{
		USkeletalMesh* SkeletalMesh = nullptr;
		UStaticMesh* StaticMesh = nullptr;
		FTransform MeshOffset;
		float Weight = 1.0f;
		bool bRandomColor = true;
	};
	TArray<FLoadedType> LoadedTypes;

	/** Used when Drivers is empty. */
	UPROPERTY(Transient)
	TObjectPtr<URoadNetDriver> FallbackDriver;

	/** Runtime state of one car. Route[0] is the waypoint behind the car, Route[1] the one it drives to. */
	struct FCar
	{
		TWeakObjectPtr<ARoadNetVehicle> Actor;
		TArray<int32> Route;
		/** Distance driven from Route[0] (cm). */
		float Dist = 0.0f;
		/** cm/s. */
		float Speed = 0.0f;
		float Accel = 0.0f;
		/** Bumper-to-bumper length (cm). */
		float Length = 480.0f;

		/** Turns this car may drive through: reserved at the stop line, released one car length after leaving. */
		struct FReservation
		{
			int32 Turn = INDEX_NONE;
			bool bInside = false;
			/** Distance driven since leaving the turn, or < 0 while not left yet. */
			float ExitDist = -1.0f;
		};
		TArray<FReservation> Reservations;

		float StuckTime = 0.0f;
		FName State;

		/* Planning scratch (rebuilt every frame). */
		/** Cum[k]: distance from the car to Route[k]. */
		TArray<float> Cum;
		float LeaderGap = 0.0f;
		float LeaderSpeed = 0.0f;
		/** Next junction ahead: Route[ApproachIndex] is the stop line; INDEX_NONE if none in sight. */
		int32 ApproachIndex = INDEX_NONE;
		int32 ApproachTurn = INDEX_NONE;
		float ApproachGap = 0.0f;
		/** No car between this one and the stop line. */
		bool bFirstInLine = false;

		bool HasReserved(int32 Turn) const { return Reservations.ContainsByPredicate([Turn](const FReservation& R) { return R.Turn == Turn; }); }
	};

	TArray<FCar> Cars;

	/** Waypoint → cars on the segment starting there (rebuilt every frame). */
	TMultiMap<int32, int32> CarsAt;

	/** Waypoints whose location / yaw changed since the last Load / Export. */
	UPROPERTY()
	TSet<int32> MovedWaypoints;

	UPROPERTY()
	TSet<int32> YawWaypoints;

	/** Per turn: turns of the same junction it must not share at the same time (crossing or merging). */
	TArray<TArray<int32>> TurnConflicts;

	/** Waypoints a car may enter the map at (no previous) / be scattered at when Play starts (lanes only). */
	TArray<int32> EntryWaypoints;
	TArray<int32> LaneWaypoints;

	FRandomStream Rng;
	float ClockSeconds = 0.0f;
	float SimTime = 0.0f;
	float SpawnCooldown = 0.0f;

	/** DriveJsonFile as an absolute path. */
	FString GetJsonPath() const;

	/** Build TurnConflicts / spawn lists from Data. */
	void BuildRuntimeGraph();

	float SegmentLength(int32 From, int32 To) const;

	/** Rebuild Entries from the data, keeping the weights of lanes already listed. */
	void RefreshEntries();

	/** Pick a free entry by weight and spawn a car there. */
	bool SpawnAtEntry();

	/** Cars wanted now: NumVehicles, or VehiclesPerHour at the simulated clock. */
	int32 ComputeTargetVehicles() const;

	/** Yaw from the neighbouring waypoints of the same lane / turn. */
	float ComputeYaw(int32 Waypoint) const;

	TArray<ARoadNetDrivePath*> GatherPaths() const;

	/** Map-space position / yaw of a car. */
	FVector CarLocation(const FCar& Car) const;
	FQuat CarRotation(const FCar& Car) const;

	/** Append random next waypoints until the route reaches Length (cm) past the car. */
	void ExtendRoute(FCar& Car, float Length);

	/** Distance along Car's route from the car to the start of Route[Index]. */
	float DistanceToRouteIndex(const FCar& Car, int32 Index) const;

	bool IsSpawnClear(const FVector& MapLocation) const;
	bool TrySpawn(int32 Waypoint, float StartSpeed);
	void RemoveCar(int32 Index);

	/** Perceive → each car's driver decides → apply its junction claims. */
	void PlanCars(float DeltaSeconds);

	/** Route, leader and next junction of a car (first planning pass). */
	void ScanAhead(int32 CarIndex);

	/** Everything the driver of a car is told this frame (uses the reservations made so far this frame). */
	FRoadNetPerception Perceive(int32 CarIndex, float DeltaSeconds) const;

	/** Pick a driver template by weight. */
	URoadNetDriver* PickDriver();

	/** Junction priority of a turn right now (higher goes first). */
	int32 TurnPriority(int32 TurnIndex) const;

	/** Free space after the junction exit behind the nearest slow / stopped car (see FRoadNetPerception::ExitRoom). */
	float ComputeExitRoom(const FCar& Car, int32 TurnStartIndex) const;

	/** Another car holds a reservation on a turn conflicting with Turn. */
	bool IsTurnTaken(int32 CarIndex, int32 Turn) const;

	/** Move the cars and their actors. */
	void MoveCars(float DeltaSeconds);

	void DrawGraph();
	void DrawSignals();
};
