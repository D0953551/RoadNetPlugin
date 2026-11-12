// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SplineComponent.h"
#include "RoadNetOutlineComponent.generated.h"

/**
 * Per-point RoadNet point id carried by the spline. The spline editor keeps it in sync on its own: points added in
 * the viewport (Alt+drag, Add Point) get None, deleted points take their id with them.
 */
UCLASS()
class CLONEROADNET_API URoadNetSplineMetadata : public USplineMetadata
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "RoadNet")
	TArray<FName> PointIds;

	virtual void InsertPoint(int32 Index, float t, bool bClosedLoop) override;
	virtual void UpdatePoint(int32 Index, float t, bool bClosedLoop) override {}
	virtual void AddPoint(float InputKey) override;
	virtual void RemovePoint(int32 Index) override;
	virtual void DuplicatePoint(int32 Index) override;
	virtual void CopyPoint(const USplineMetadata* FromSplineMetadata, int32 FromIndex, int32 ToIndex) override;
	virtual void Reset(int32 NumPoints) override;
	virtual void Fixup(int32 NumPoints, USplineComponent* SplineComp) override;
};

/** Linear outline of one RoadNet surface piece / marking (closed loop, or an open centre line); each point knows its
    RoadNet point id. */
UCLASS(ClassGroup = (RoadNet))
class CLONEROADNET_API URoadNetOutlineComponent : public USplineComponent
{
	GENERATED_BODY()

public:
	URoadNetOutlineComponent(const FObjectInitializer& ObjectInitializer);

	virtual USplineMetadata* GetSplinePointsMetadata() override { return PointMetadata; }
	virtual const USplineMetadata* GetSplinePointsMetadata() const override { return PointMetadata; }
	virtual void PostLoad() override;

	/** Closed outline (surfaces, area markings) or open polyline (line marking centre lines). */
	UPROPERTY()
	bool bClosedOutline = true;

	/** Replace all points (world space) with their ids. Points are linear; the loop follows bClosedOutline. */
	void SetPoints(const TArray<FVector>& WorldPoints, const TArray<FName>& PointIds);

	/** Force linear points (the editor may add curve points) and the loop state, and keep the id list sized. */
	void Normalize();

	FName GetPointId(int32 Index) const;
	void SetPointId(int32 Index, FName Id);

private:
	UPROPERTY(Instanced)
	TObjectPtr<URoadNetSplineMetadata> PointMetadata;
};
