// Copyright KopherBit. All Rights Reserved.

#include "RoadNetVehicle.h"
#include "Components/SceneComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	constexpr float MaxSteerAngle = 40.0f;

	/* Shown only: the box below does the query collision. */
	void SetupVisual(UPrimitiveComponent* Comp)
	{
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetSimulatePhysics(false);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
	}

	/* Give the paint colour to every slot whose material name contains one of Keywords. */
	void ApplyPaint(UMeshComponent* Mesh, const FLinearColor& Paint, const TArray<FString>& Keywords, const TArray<FName>& ParamNames)
	{
		for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Mat = Mesh->GetMaterial(i);
			if (Mat == nullptr) continue;
			const FString MatName = Mat->GetName();
			if (!Keywords.ContainsByPredicate([&MatName](const FString& K) { return !K.IsEmpty() && MatName.Contains(K); })) continue;
			UMaterialInstanceDynamic* MID = Mesh->CreateDynamicMaterialInstance(i, Mat);
			if (MID == nullptr) continue;
			for (const FName& Param : ParamNames) MID->SetVectorParameterValue(Param, Paint);
		}
	}
}

ARoadNetVehicle::ARoadNetVehicle()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	SetRootComponent(SceneRoot);

	PoseableMesh = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("SkeletalMesh"));
	PoseableMesh->SetupAttachment(SceneRoot);
	SetupVisual(PoseableMesh);

	StaticMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StaticMesh"));
	StaticMeshComponent->SetupAttachment(SceneRoot);
	SetupVisual(StaticMeshComponent);

	/* Kinematic: never simulates, but blocks traces so lidar / cameras can hit the car. */
	Collision = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Collision->SetupAttachment(SceneRoot);
	Collision->SetMobility(EComponentMobility::Movable);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionObjectType(ECC_Vehicle);
	Collision->SetCollisionResponseToAllChannels(ECR_Block);
	Collision->SetGenerateOverlapEvents(false);
	Collision->SetHiddenInGame(true);
}

void ARoadNetVehicle::SetupMesh(USkeletalMesh* SkeletalMesh, UStaticMesh* StaticMesh, const FTransform& MeshOffset,
	const FLinearColor* Paint, const TArray<FString>& SlotKeywords, const TArray<FName>& ParamNames)
{
	const bool bSkeletal = SkeletalMesh != nullptr;
	UMeshComponent* Shown = nullptr;

	PoseableMesh->SetSkinnedAssetAndUpdate(SkeletalMesh);
	PoseableMesh->SetRelativeTransform(MeshOffset);
	PoseableMesh->SetVisibility(bSkeletal);
	StaticMeshComponent->SetStaticMesh(bSkeletal ? nullptr : StaticMesh);
	StaticMeshComponent->SetRelativeTransform(MeshOffset);
	StaticMeshComponent->SetVisibility(!bSkeletal);
	if (bSkeletal) Shown = PoseableMesh;
	else if (StaticMesh != nullptr) Shown = StaticMeshComponent;

	Wheels.Reset();
	MeshLength = 0.0f;
	if (Shown == nullptr) return;

	if (Paint != nullptr) ApplyPaint(Shown, *Paint, SlotKeywords, ParamNames);

	/* Collision box = mesh bounds in the actor's frame. */
	const FBox Box = (bSkeletal ? SkeletalMesh->GetBounds().GetBox() : StaticMesh->GetBoundingBox()).TransformBy(MeshOffset);
	if (Box.IsValid)
	{
		Collision->SetBoxExtent(Box.GetExtent());
		Collision->SetRelativeLocation(Box.GetCenter());
		MeshLength = 2.0f * Box.GetExtent().X;
	}

	if (!bSkeletal) return;

	/* Wheel bones: any bone named *wheel*, front ones contain "front" (CARLA: Wheel_Front_Left ...). */
	float FrontX = 0.0f, RearX = 0.0f, RadiusSum = 0.0f;
	int32 NumFront = 0, NumRear = 0;
	for (int32 i = 0; i < PoseableMesh->GetNumBones(); ++i)
	{
		const FName Bone = PoseableMesh->GetBoneName(i);
		const FString Name = Bone.ToString();
		if (!Name.Contains(TEXT("wheel"))) continue;

		FWheel& W = Wheels.AddDefaulted_GetRef();
		W.Bone = Bone;
		W.bFront = Name.Contains(TEXT("front"));
		W.BaseRotation = PoseableMesh->GetBoneRotationByName(Bone, EBoneSpaces::ComponentSpace).Quaternion();
		const FVector Pos = PoseableMesh->GetBoneLocationByName(Bone, EBoneSpaces::ComponentSpace);
		RadiusSum += Pos.Z;
		if (W.bFront) { FrontX += Pos.X; ++NumFront; }
		else { RearX += Pos.X; ++NumRear; }
	}
	/* Mesh origin on the ground → bone height is the wheel radius. */
	if (Wheels.Num() > 0 && RadiusSum / Wheels.Num() > 10.0f) WheelRadius = RadiusSum / Wheels.Num();
	if (NumFront > 0 && NumRear > 0) WheelBase = FMath::Max(50.0f, FMath::Abs(FrontX / NumFront - RearX / NumRear));
}

void ARoadNetVehicle::UpdateWheels(float Distance, float YawDelta, float DeltaSeconds)
{
	if (Wheels.Num() == 0) return;

	SpinAngle = FMath::Fmod(SpinAngle + Distance / WheelRadius, 2.0f * PI);

	/* Bicycle model: steer = atan(wheelbase × curvature), smoothed so the wheels do not flicker. */
	float Target = 0.0f;
	if (Distance > 1.0f)
	{
		Target = FMath::RadiansToDegrees(FMath::Atan(WheelBase * FMath::DegreesToRadians(YawDelta) / Distance));
		Target = FMath::Clamp(Target, -MaxSteerAngle, MaxSteerAngle);
	}
	if (Distance > 0.0f) SteerAngle = FMath::FInterpTo(SteerAngle, Target, DeltaSeconds, 6.0f);

	/* Component space: car forward +X, right +Y, up +Z. Spin about +Y rolls the top of the wheel forward. */
	const FQuat Spin(FVector::RightVector, SpinAngle);
	const FQuat Steer(FVector::UpVector, FMath::DegreesToRadians(SteerAngle));
	for (const FWheel& W : Wheels)
	{
		const FQuat Rot = W.bFront ? Steer * Spin * W.BaseRotation : Spin * W.BaseRotation;
		PoseableMesh->SetBoneRotationByName(W.Bone, Rot.Rotator(), EBoneSpaces::ComponentSpace);
	}
}
