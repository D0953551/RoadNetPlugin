// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RoadNetBuildingTypes.generated.h"

/** One building of a *.building.ue5.json (buildings[]). */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetBuilding
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Id;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Group;

	/** Ground outline (map space cm, group offset already applied). */
	UPROPERTY()
	TArray<FVector> Footprint;

	/** Z of the footprint (cm). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float BaseZ = 0.0f;

	/** True height above the base (cm): LiDAR, or floors x 3 m. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float Height = 0.0f;

	/** Where Height came from ("LiDAR(CSV)", "B1D*3m" ...). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString HeightSource;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 Floors = 0;
};

/** One building group (groups[]) and whether it is built. */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetBuildingGroup
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Id;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	int32 NumBuildings = 0;

	/** Offset RoadNet Studio applied to the group (cm, already in the footprints — for reference only). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FVector2D Offset = FVector2D::ZeroVector;

	/** Preview and generate this group. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bEnabled = true;
};

/** Everything the building importer needs from a *.building.ue5.json. */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetBuildingData
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Project;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString SourceFile;

	UPROPERTY()
	TArray<FRoadNetBuilding> Buildings;

	bool IsEmpty() const { return Buildings.Num() == 0; }
};
