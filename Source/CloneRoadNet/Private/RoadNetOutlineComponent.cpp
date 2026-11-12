// Copyright KopherBit. All Rights Reserved.

#include "RoadNetOutlineComponent.h"

// ---------------------------------------------------------------------------
// URoadNetSplineMetadata
// ---------------------------------------------------------------------------

void URoadNetSplineMetadata::InsertPoint(int32 Index, float t, bool bClosedLoop)
{
	/* Note: USplineComponent::AddSplinePointAtIndex passes its arguments as (InputKey, Index); keys are
	   sequential (0..N-1) for our splines, so both equal the insert index — clamp in any case. */
	Modify();
	PointIds.Insert(NAME_None, FMath::Clamp(Index, 0, PointIds.Num()));
}

void URoadNetSplineMetadata::AddPoint(float InputKey)
{
	Modify();
	PointIds.Add(NAME_None);
}

void URoadNetSplineMetadata::RemovePoint(int32 Index)
{
	if (!PointIds.IsValidIndex(Index)) return;
	Modify();
	PointIds.RemoveAt(Index);
}

void URoadNetSplineMetadata::DuplicatePoint(int32 Index)
{
	/* The copy is a new point — it must not share the original's id. */
	if (!PointIds.IsValidIndex(Index)) return;
	Modify();
	PointIds.Insert(NAME_None, Index + 1);
}

void URoadNetSplineMetadata::CopyPoint(const USplineMetadata* FromSplineMetadata, int32 FromIndex, int32 ToIndex)
{
	const URoadNetSplineMetadata* From = Cast<URoadNetSplineMetadata>(FromSplineMetadata);
	if (From == nullptr || !From->PointIds.IsValidIndex(FromIndex) || !PointIds.IsValidIndex(ToIndex)) return;
	Modify();
	PointIds[ToIndex] = From->PointIds[FromIndex];
}

void URoadNetSplineMetadata::Reset(int32 NumPoints)
{
	Modify();
	PointIds.Reset(NumPoints);
}

void URoadNetSplineMetadata::Fixup(int32 NumPoints, USplineComponent* SplineComp)
{
	if (PointIds.Num() != NumPoints)
	{
		PointIds.SetNum(NumPoints);
	}
}

// ---------------------------------------------------------------------------
// URoadNetOutlineComponent
// ---------------------------------------------------------------------------

URoadNetOutlineComponent::URoadNetOutlineComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PointMetadata = ObjectInitializer.CreateDefaultSubobject<URoadNetSplineMetadata>(this, TEXT("PointMetadata"));
	PointMetadata->SetFlags(RF_Transactional);
}

void URoadNetOutlineComponent::PostLoad()
{
	Super::PostLoad();
	if (PointMetadata != nullptr)
	{
		PointMetadata->Fixup(GetNumberOfSplinePoints(), this);
	}
}

void URoadNetOutlineComponent::SetPoints(const TArray<FVector>& WorldPoints, const TArray<FName>& PointIds)
{
	ClearSplinePoints(false);
	for (const FVector& P : WorldPoints)
	{
		AddSplinePoint(P, ESplineCoordinateSpace::World, false);
	}
	for (int32 i = 0; i < WorldPoints.Num(); ++i)
	{
		SetSplinePointType(i, ESplinePointType::Linear, false);
		SetPointId(i, PointIds.IsValidIndex(i) ? PointIds[i] : NAME_None);
	}
	SetClosedLoop(bClosedOutline, false);
	UpdateSpline();
}

void URoadNetOutlineComponent::Normalize()
{
	const int32 N = GetNumberOfSplinePoints();
	if (PointMetadata != nullptr)
	{
		PointMetadata->Fixup(N, this);
	}

	bool bChanged = (IsClosedLoop() != bClosedOutline);
	for (int32 i = 0; i < N; ++i)
	{
		if (GetSplinePointType(i) != ESplinePointType::Linear)
		{
			SetSplinePointType(i, ESplinePointType::Linear, false);
			bChanged = true;
		}
	}
	if (bChanged)
	{
		SetClosedLoop(bClosedOutline, false);
		UpdateSpline();
	}
}

FName URoadNetOutlineComponent::GetPointId(int32 Index) const
{
	return (PointMetadata != nullptr && PointMetadata->PointIds.IsValidIndex(Index)) ? PointMetadata->PointIds[Index] : NAME_None;
}

void URoadNetOutlineComponent::SetPointId(int32 Index, FName Id)
{
	if (PointMetadata == nullptr) return;
	if (PointMetadata->PointIds.Num() < GetNumberOfSplinePoints())
	{
		PointMetadata->PointIds.SetNum(GetNumberOfSplinePoints());
	}
	if (PointMetadata->PointIds.IsValidIndex(Index))
	{
		PointMetadata->PointIds[Index] = Id;
	}
}
