// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RoadNetDriveTypes.generated.h"

class USkeletalMesh;
class UStaticMesh;

/** Light of one movement in a signal phase (SUMO letters G / g / y / r). */
UENUM(BlueprintType)
enum class ERoadNetLight : uint8
{
	Red,
	Yellow,
	/** g: green, but give way to conflicting traffic. */
	GreenYield,
	/** G: green with priority. */
	Green
};

/** How a signal (junction) is run. */
UENUM(BlueprintType)
enum class ERoadNetSignalMode : uint8
{
	/** Fixed-time programme of the drive.json. */
	Program,
	/** Stay in one phase (HoldPhase index) — set the lights by hand. */
	HoldPhase,
	/** Every movement red. */
	AllRed,
	/** Lamps flash yellow; cars treat it as green-but-give-way. */
	FlashYellow
};

/** One node of the drive graph (waypoints[] of a *.drive.ue5.json; index == id). */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetWaypoint
{
	GENERATED_BODY()

	/** Map space (cm). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float Yaw = 0.0f;

	/** Distance along its lane / turn (cm). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float SCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float SpeedLimitKmh = 50.0f;

	/** Inside a junction (on a turn). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	bool bJunction = false;

	/** Index into FRoadNetDriveData::Turns, or INDEX_NONE on a lane. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 Turn = INDEX_NONE;

	/** SUMO lane id (":J0_1_0" inside junctions). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Lane;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<int32> Next;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<int32> Previous;
};

/** A lane between two junctions (lanes[]). */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetLane
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Id;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<int32> Waypoints;
};

/** A path through a junction from one lane to another (turns[]). */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetTurn
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Id;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName FromLane;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName ToLane;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Junction;

	/** "<from edge>><to edge>" — the key of the signal lights. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Movement;

	/** s (straight), r (right), l (left), t (U-turn) — sets who yields at unsignalised junctions. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Dir;

	/** Signal controlling this turn (None = unsignalised). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Signal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<int32> Waypoints;
};

USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetSignalPhase
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float Duration = 0.0f;

	/** Movement → light. Movements not listed are red. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TMap<FName, ERoadNetLight> Lights;
};

/** Fixed-time signal programme (signals[]). */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetSignal
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Id;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float Offset = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FRoadNetSignalPhase> Phases;

	/** Sum of the phase durations. */
	float CycleLength() const
	{
		float Sum = 0.0f;
		for (const FRoadNetSignalPhase& P : Phases) Sum += P.Duration;
		return Sum;
	}

	/** Light of Movement at Time (s). */
	ERoadNetLight GetLight(FName Movement, float Time) const
	{
		const float Cycle = CycleLength();
		if (Cycle <= 0.0f) return ERoadNetLight::Green;
		float T = FMath::Fmod(Time + Offset, Cycle);
		if (T < 0.0f) T += Cycle;
		for (const FRoadNetSignalPhase& P : Phases)
		{
			if (T < P.Duration)
			{
				const ERoadNetLight* Light = P.Lights.Find(Movement);
				return Light ? *Light : ERoadNetLight::Red;
			}
			T -= P.Duration;
		}
		return ERoadNetLight::Red;
	}
};

/** Spawn weight of one map entry (a waypoint without previous). */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetEntrySetting
{
	GENERATED_BODY()

	/** SUMO lane the entry starts. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Lane;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 Waypoint = INDEX_NONE;

	/** Relative chance that a new car enters here. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0.0"))
	float Weight = 1.0f;
};

/** One car model the traffic picks from. */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetVehicleType
{
	GENERATED_BODY()

	/** Car mesh with wheel bones (Wheel_Front_Left ...), used when set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	/** Used when SkeletalMesh is empty (no wheel animation). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	TSoftObjectPtr<UStaticMesh> StaticMesh;

	/** Mesh placement relative to the waypoint (lane centre on the road, facing +X). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	FTransform MeshOffset;

	/** Relative chance this model is picked. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0.0"))
	float Weight = 1.0f;

	/** Paint the body with a random PaintColors entry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bRandomColor = true;
};

/** Everything the traffic needs from a *.drive.ue5.json. */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetDriveData
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Project;

	/** File the data was read from (Export Json reads it again and writes the edits into it). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString SourceFile;

	UPROPERTY()
	TArray<FRoadNetWaypoint> Waypoints;

	UPROPERTY()
	TArray<FRoadNetLane> Lanes;

	UPROPERTY()
	TArray<FRoadNetTurn> Turns;

	UPROPERTY()
	TArray<FRoadNetSignal> Signals;

	/** Parser version that produced this data (0 = saved by an older plugin). Older data is re-read on Play. */
	UPROPERTY()
	int32 Version = 0;

	/** Bump when the parser starts reading something new that driving depends on. */
	static constexpr int32 CurrentVersion = 2;

	bool IsEmpty() const { return Waypoints.Num() == 0; }

	const FRoadNetSignal* FindSignal(FName Id) const
	{
		return Signals.FindByPredicate([Id](const FRoadNetSignal& S) { return S.Id == Id; });
	}
};
