// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoadNetDriveTypes.h"
#include "RoadNetTrafficLight.generated.h"

class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class ARoadNetTrafficManager;

/** Where the light state comes from. */
UENUM(BlueprintType)
enum class ERoadNetLightSource : uint8
{
	/** Lights are set by hand (Details) or by SetLight / SetHeadLights (Blueprint / C++). */
	Manual,
	/** While playing, follow SignalId / Movements of the TrafficManager (the drive.json signals and their modes). */
	Signal
};

UENUM(BlueprintType)
enum class ERoadNetHeadLayout : uint8
{
	/** Lamps side by side (red on the viewer's left). */
	Horizontal,
	/** Lamps stacked (red on top). */
	Vertical
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FRoadNetLightChanged, ERoadNetLight, NewLight);

/**
 * Generic three-lamp traffic light (Taiwan style), built from engine basic shapes — no assets needed.
 *
 *  - Long heads hang under a mast arm and face the actor's +X (point +X at the approaching cars).
 *    The arm reaches out at ArmYaw (90 = +Y); each long-head lamp has its own visor.
 *  - The near head sits on the pole (vertical box, one cap on top), turned by NearHeadYaw, with its own light.
 *  - Every head is double-sided (both faces show the same light).
 *
 * Signal mode reads the TrafficManager every frame: each head shows the most permissive light of its movements
 * (G > g > y > r), and flashes yellow when the signal is in FlashYellow mode.
 */
UCLASS(BlueprintType, hidecategories = (Physics, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetTrafficLight : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetTrafficLight();

	// ---------------------------------------------------------------------
	// Signal
	// ---------------------------------------------------------------------

	/** Manual = use the lights below; Signal = follow the TrafficManager while playing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Signal")
	ERoadNetLightSource Source = ERoadNetLightSource::Manual;

	/** Light of the mast-arm heads. GreenYield shows green. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RoadNet|Signal")
	ERoadNetLight LongLight = ERoadNetLight::Red;

	/** Light of the near (pole) head. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RoadNet|Signal")
	ERoadNetLight NearLight = ERoadNetLight::Red;

	/** Lit lamps blink (flashing signal). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "RoadNet|Signal")
	bool bBlink = false;

	/** Traffic manager with the drive.json. Empty = the first one in the level. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Signal")
	TObjectPtr<ARoadNetTrafficManager> TrafficManager;

	/** signals[].id of the drive.json (J1 ...). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Signal")
	FName SignalId;

	/** Movements the long heads show ("<from edge>><to edge>"). Log Signal Movements lists them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Signal")
	TArray<FName> LongMovements;

	/** Movements the near head shows. Empty = same as LongMovements. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Signal")
	TArray<FName> NearMovements;

	/** Facility id of the pole this light was generated from (empty when placed by hand). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Signal")
	FString PoleId;

	/** Set every head to NewLight (no blinking). In Signal mode the next frame overwrites it. */
	UFUNCTION(BlueprintCallable, Category = "RoadNet|Signal")
	void SetLight(ERoadNetLight NewLight);

	/** Set the long and near heads separately. */
	UFUNCTION(BlueprintCallable, Category = "RoadNet|Signal")
	void SetHeadLights(ERoadNetLight NewLongLight, ERoadNetLight NewNearLight, bool bNewBlink);

	UFUNCTION(BlueprintPure, Category = "RoadNet|Signal")
	ERoadNetLight GetLight() const { return LongLight; }

	/** Fired when the long-head light changes. */
	UPROPERTY(BlueprintAssignable, Category = "RoadNet|Signal")
	FRoadNetLightChanged OnLightChanged;

	/** Write the signals of the TrafficManager and their movements to the Output Log. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Signal")
	void LogSignalMovements();

	// ---------------------------------------------------------------------
	// Shape (cm)
	// ---------------------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape", meta = (ClampMin = "100.0"))
	float PoleHeight = 600.0f;

	/** Mast arm length. 0 = no arm (and no long heads). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape", meta = (ClampMin = "0.0"))
	float ArmLength = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape", meta = (ClampMin = "100.0"))
	float ArmHeight = 550.0f;

	/** Direction the arm reaches, relative to the actor (90 = +Y). Generated lights point it across the nearest lane. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape")
	float ArmYaw = 90.0f;

	/** Heads on the arm (1 or 2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape", meta = (ClampMin = "1", ClampMax = "2"))
	int32 LongHeadCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape")
	ERoadNetHeadLayout LongLayout = ERoadNetHeadLayout::Horizontal;

	/** Head on the pole. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape")
	bool bNearHead = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape", meta = (ClampMin = "50.0", EditCondition = "bNearHead"))
	float NearHeadHeight = 500.0f;

	/** Direction the near head faces, relative to the actor (0 = same as the long heads). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape", meta = (EditCondition = "bNearHead"))
	float NearHeadYaw = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Shape", meta = (EditCondition = "bNearHead"))
	ERoadNetHeadLayout NearLayout = ERoadNetHeadLayout::Vertical;

	// ---------------------------------------------------------------------
	// Look
	// ---------------------------------------------------------------------

	/** Lamp material with a "Color" vector parameter (plug it into Emissive for a glow). Empty = BasicShapeMaterial. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Look")
	TObjectPtr<UMaterialInterface> LampMaterial;

	/** Off lamps are the lit colour times this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Look", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OffBrightness = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Look")
	FLinearColor RedColor = FLinearColor(1.0f, 0.03f, 0.02f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Look")
	FLinearColor YellowColor = FLinearColor(1.0f, 0.55f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Look")
	FLinearColor GreenColor = FLinearColor(0.0f, 0.8f, 0.25f);

	/** Blink period (s) for flashing signals. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Look", meta = (ClampMin = "0.1"))
	float BlinkPeriod = 1.0f;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	static constexpr int32 NumStripes = 8;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> SphereMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMesh;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Parts")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Parts")
	TObjectPtr<UStaticMeshComponent> Base;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Parts")
	TObjectPtr<UStaticMeshComponent> Pole;

	/** Yellow / black warning bands near the bottom of the pole. */
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Parts")
	TArray<TObjectPtr<UStaticMeshComponent>> Stripes;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Parts")
	TObjectPtr<UStaticMeshComponent> Arm;

	/** Components of the heads (rebuilt whenever the shape changes). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> HeadParts;

	/** Red, yellow, green material of each head (3 per head, long heads first, the near head last). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> LampMaterials;

	/** Whether head i (LampMaterials[3i..3i+2]) is the near head. */
	TArray<bool> HeadIsNear;

	/** Pole grey, housing black, stripe yellow, stripe black. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BodyMaterials;

	ERoadNetLight ShownLongLight = ERoadNetLight::Red;
	bool bShownLampsOn = true;

	/** Place the pole, stripes and arm. */
	void LayoutPole();

	/** Destroy and rebuild every head. */
	void BuildHeads();

	/** One double-sided head, centred at Location (actor space) and facing Yaw. Near heads get one cap on top,
	    long heads a visor per lamp. */
	void BuildHead(const FVector& Location, float Yaw, ERoadNetHeadLayout Layout, bool bNear);

	/** Visor: top plate (Width across) tilted down, two cheeks. Face = +1 front, -1 back. */
	void AddVisor(USceneComponent* Head, const FVector& VisorBase, float Width, float Face, UMaterialInterface* Material);

	/** Unit vector of the arm in actor space. */
	FVector ArmDirection() const;

	UStaticMeshComponent* AddPart(USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Location, const FVector& SizeCm,
		const FRotator& Rotation, UMaterialInterface* Material);

	/** Body materials (created when missing). */
	void EnsureBodyMaterials();

	/** Colour every lamp for the current lights. */
	void UpdateLamps();

	/** True while blinking lamps are in their lit half. */
	bool LampsOn() const;

	/** TrafficManager, or the first one in the level. */
	ARoadNetTrafficManager* ResolveManager();
};
