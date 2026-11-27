// Copyright KopherBit. All Rights Reserved.

#include "RoadNetTrafficLight.h"
#include "CloneRoadNetModule.h"
#include "RoadNetTrafficManager.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"

namespace
{
	const TCHAR* BasicShapeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	const FName ColorParamName = TEXT("Color");

	/* Basic shapes are 100 cm: cube 100^3, sphere Ø100, cylinder Ø100 x 100 along Z — all centred on the pivot.
	   Head frame: +X = facing, lamps along Y (horizontal) or Z (vertical). */
	constexpr float HousingDepth = 25.0f;
	constexpr float HousingWidth = 32.0f;    /* across the lamps */
	constexpr float HousingLength = 95.0f;   /* along the lamps */
	constexpr float LampSize = 22.0f;
	constexpr float LampThickness = 6.0f;
	constexpr float LampSpacing = 30.0f;
	constexpr float VisorDepth = 16.0f;      /* how far the visor sticks out */
	constexpr float VisorThickness = 1.5f;
	constexpr float VisorSideHeight = 13.0f;
	constexpr float PoleRadius = 10.0f;
	constexpr float ArmRadius = 7.0f;
	constexpr float StripeBottom = 80.0f;
	constexpr float StripeHeight = 20.0f;
	constexpr float LongHeadSpacing = 115.0f;

	enum EBody { BodyPole, BodyHousing, BodyStripeYellow, BodyStripeBlack, BodyCount };

	const FLinearColor BodyColors[BodyCount] = {
		FLinearColor(0.35f, 0.35f, 0.35f),
		FLinearColor(0.02f, 0.02f, 0.02f),
		FLinearColor(1.0f, 0.7f, 0.0f),
		FLinearColor(0.02f, 0.02f, 0.02f),
	};

	/* 0 red, 1 yellow, 2 green. */
	int32 LampIndex(ERoadNetLight Light)
	{
		switch (Light)
		{
		case ERoadNetLight::Red: return 0;
		case ERoadNetLight::Yellow: return 1;
		default: return 2;
		}
	}

	UStaticMeshComponent* MakeFixedPart(AActor* Owner, USceneComponent* Parent, const FName Name, UStaticMesh* Mesh, bool bCollision)
	{
		UStaticMeshComponent* C = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Parent);
		C->SetStaticMesh(Mesh);
		C->SetCanEverAffectNavigation(false);
		if (!bCollision) C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return C;
	}

	void Place(UStaticMeshComponent* C, const FVector& Location, const FVector& SizeCm, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		C->SetRelativeLocationAndRotation(Location, Rotation);
		C->SetRelativeScale3D(SizeCm / 100.0f);
	}
}

ARoadNetTrafficLight::ARoadNetTrafficLight()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	CubeMesh = CubeFinder.Object;
	SphereMesh = SphereFinder.Object;
	CylinderMesh = CylinderFinder.Object;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	Base = MakeFixedPart(this, SceneRoot, TEXT("Base"), CylinderMesh, true);
	Pole = MakeFixedPart(this, SceneRoot, TEXT("Pole"), CylinderMesh, true);
	for (int32 i = 0; i < NumStripes; ++i)
	{
		Stripes.Add(MakeFixedPart(this, SceneRoot, *FString::Printf(TEXT("Stripe%d"), i), CylinderMesh, false));
	}
	Arm = MakeFixedPart(this, SceneRoot, TEXT("Arm"), CylinderMesh, true);

	Tags = { TEXT("RoadNet"), TEXT("TrafficLight") };
}

void ARoadNetTrafficLight::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	EnsureBodyMaterials();
	LayoutPole();
	BuildHeads();
	UpdateLamps();
}

void ARoadNetTrafficLight::BeginPlay()
{
	Super::BeginPlay();
	/* Play-in-editor copies drop transient materials and head components — rebuild them. */
	BodyMaterials.Reset();
	EnsureBodyMaterials();
	LayoutPole();
	BuildHeads();
	UpdateLamps();
}

void ARoadNetTrafficLight::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (Source == ERoadNetLightSource::Signal && !SignalId.IsNone())
	{
		if (ARoadNetTrafficManager* Manager = ResolveManager())
		{
			/* Most permissive light of the movements (enum order Red < Yellow < GreenYield < Green). */
			auto Combine = [&](const TArray<FName>& Movements, ERoadNetLight Current)
			{
				bool bAny = false;
				ERoadNetLight Best = ERoadNetLight::Red;
				for (const FName& M : Movements)
				{
					ERoadNetLight L;
					if (!Manager->GetSignalLight(SignalId, M, L)) continue;
					if (!bAny || static_cast<uint8>(L) > static_cast<uint8>(Best)) Best = L;
					bAny = true;
				}
				return bAny ? Best : Current;
			};

			if (Manager->GetSignalMode(SignalId) == ERoadNetSignalMode::FlashYellow)
			{
				SetHeadLights(ERoadNetLight::Yellow, ERoadNetLight::Yellow, true);
			}
			else
			{
				const ERoadNetLight NewLong = Combine(LongMovements, LongLight);
				const ERoadNetLight NewNear = Combine(NearMovements.Num() > 0 ? NearMovements : LongMovements, NearLight);
				SetHeadLights(NewLong, NewNear, false);
			}
		}
	}

	if (bBlink && LampsOn() != bShownLampsOn) UpdateLamps();
}

void ARoadNetTrafficLight::SetLight(ERoadNetLight NewLight)
{
	SetHeadLights(NewLight, NewLight, false);
}

void ARoadNetTrafficLight::SetHeadLights(ERoadNetLight NewLongLight, ERoadNetLight NewNearLight, bool bNewBlink)
{
	if (NewLongLight == LongLight && NewNearLight == NearLight && bNewBlink == bBlink) return;
	LongLight = NewLongLight;
	NearLight = NewNearLight;
	bBlink = bNewBlink;
	UpdateLamps();
}

bool ARoadNetTrafficLight::LampsOn() const
{
	if (!bBlink) return true;
	const UWorld* World = GetWorld();
	const double Time = World ? World->GetTimeSeconds() : 0.0;
	return FMath::Fmod(Time, static_cast<double>(BlinkPeriod)) < BlinkPeriod * 0.5;
}

ARoadNetTrafficManager* ARoadNetTrafficLight::ResolveManager()
{
	if (TrafficManager == nullptr && GetWorld() != nullptr)
	{
		TActorIterator<ARoadNetTrafficManager> It(GetWorld());
		if (It) TrafficManager = *It;
	}
	return TrafficManager;
}

void ARoadNetTrafficLight::LogSignalMovements()
{
	ARoadNetTrafficManager* Manager = ResolveManager();
	if (Manager == nullptr || Manager->GetDriveData().Signals.Num() == 0)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] No traffic manager with loaded signals in this level (Load Json on the RoadNetTrafficManager first)."), *GetName());
		return;
	}
	for (const FRoadNetSignal& Signal : Manager->GetDriveData().Signals)
	{
		TSet<FName> Movements;
		for (const FRoadNetSignalPhase& Phase : Signal.Phases)
		{
			for (const TPair<FName, ERoadNetLight>& L : Phase.Lights) Movements.Add(L.Key);
		}
		TArray<FString> Names;
		for (const FName& M : Movements) Names.Add(M.ToString());
		Names.Sort();
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Signal %s (cycle %.0f s): %s"), *GetName(), *Signal.Id.ToString(), Signal.CycleLength(),
			*FString::Join(Names, TEXT(", ")));
	}
}

void ARoadNetTrafficLight::EnsureBodyMaterials()
{
	if (BodyMaterials.Num() == BodyCount) return;
	UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterialPath);
	if (Basic == nullptr) return;
	BodyMaterials.Reset();
	for (int32 i = 0; i < BodyCount; ++i)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Basic, this);
		MID->SetVectorParameterValue(ColorParamName, BodyColors[i]);
		BodyMaterials.Add(MID);
	}
}

void ARoadNetTrafficLight::LayoutPole()
{
	if (Pole == nullptr) return;
	const bool bMaterials = BodyMaterials.Num() == BodyCount;

	Place(Base, FVector(0, 0, 5), FVector(50, 50, 10));
	Place(Pole, FVector(0, 0, PoleHeight * 0.5f), FVector(PoleRadius * 2, PoleRadius * 2, PoleHeight));
	for (int32 i = 0; i < Stripes.Num(); ++i)
	{
		const float Z = StripeBottom + (i + 0.5f) * StripeHeight;
		Place(Stripes[i], FVector(0, 0, Z), FVector(PoleRadius * 2 + 1, PoleRadius * 2 + 1, StripeHeight));
		Stripes[i]->SetVisibility(Z + StripeHeight * 0.5f < PoleHeight);
		if (bMaterials) Stripes[i]->SetMaterial(0, BodyMaterials[(i % 2 == 0) ? BodyStripeYellow : BodyStripeBlack]);
	}

	const bool bArm = ArmLength > 1.0f;
	const FVector Dir = ArmDirection();
	const float ArmZ = FMath::Min(ArmHeight, PoleHeight - ArmRadius);
	/* The cylinder runs along its Z - turn Z onto the arm direction. */
	Place(Arm, Dir * (ArmLength * 0.5f) + FVector(0, 0, ArmZ), FVector(ArmRadius * 2, ArmRadius * 2, ArmLength),
		FRotationMatrix::MakeFromZ(Dir).Rotator());
	Arm->SetVisibility(bArm);
	Arm->SetCollisionEnabled(bArm ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);

	if (bMaterials)
	{
		Base->SetMaterial(0, BodyMaterials[BodyHousing]);
		Pole->SetMaterial(0, BodyMaterials[BodyPole]);
		Arm->SetMaterial(0, BodyMaterials[BodyPole]);
	}
}

UStaticMeshComponent* ARoadNetTrafficLight::AddPart(USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Location,
	const FVector& SizeCm, const FRotator& Rotation, UMaterialInterface* Material)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	C->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetupAttachment(Parent);
	C->SetRelativeLocationAndRotation(Location, Rotation);
	C->SetRelativeScale3D(SizeCm / 100.0f);
	if (Material) C->SetMaterial(0, Material);
	C->RegisterComponent();
	HeadParts.Add(C);
	return C;
}

void ARoadNetTrafficLight::BuildHeads()
{
	for (USceneComponent* C : HeadParts)
	{
		if (IsValid(C)) C->DestroyComponent();
	}
	HeadParts.Reset();
	LampMaterials.Reset();
	HeadIsNear.Reset();
	if (SceneRoot == nullptr || CubeMesh == nullptr || SphereMesh == nullptr) return;

	/* Long heads hang under the arm, the first one near its end. */
	if (ArmLength > 1.0f)
	{
		const FVector Dir = ArmDirection();
		const float ArmZ = FMath::Min(ArmHeight, PoleHeight - ArmRadius);
		const float HalfAlong = (LongLayout == ERoadNetHeadLayout::Horizontal ? HousingLength : HousingWidth) * 0.5f;
		const float HalfDown = (LongLayout == ERoadNetHeadLayout::Horizontal ? HousingWidth : HousingLength) * 0.5f;
		const float Z = ArmZ - ArmRadius - HalfDown;
		/* Heads line up with the arm: they face one of the two arm normals — the one closer to the actor's +X. */
		const float FaceA = FRotator::NormalizeAxis(ArmYaw - 90.0f);
		const float FaceB = FRotator::NormalizeAxis(ArmYaw + 90.0f);
		const float HeadYaw = FMath::Abs(FaceA) <= FMath::Abs(FaceB) ? FaceA : FaceB;
		for (int32 i = 0; i < FMath::Clamp(LongHeadCount, 1, 2); ++i)
		{
			const float Along = FMath::Max(ArmLength - HalfAlong - 10.0f - i * LongHeadSpacing, PoleRadius + HalfAlong + 30.0f);
			BuildHead(Dir * Along + FVector(0, 0, Z), HeadYaw, LongLayout, false);
		}
	}

	/* Near head on the pole, pushed out in the direction it faces. */
	if (bNearHead)
	{
		const FVector Dir = FRotator(0, NearHeadYaw, 0).Vector();
		BuildHead(Dir * (PoleRadius + HousingDepth * 0.5f + LampThickness + 4.0f) + FVector(0, 0, NearHeadHeight), NearHeadYaw, NearLayout, true);
	}
}

FVector ARoadNetTrafficLight::ArmDirection() const
{
	return FRotator(0.0, ArmYaw, 0.0).Vector();
}

void ARoadNetTrafficLight::BuildHead(const FVector& Location, float Yaw, ERoadNetHeadLayout Layout, bool bNear)
{
	USceneComponent* Head = NewObject<USceneComponent>(this, NAME_None, RF_Transient);
	Head->CreationMethod = EComponentCreationMethod::UserConstructionScript;
	Head->SetupAttachment(SceneRoot);
	Head->SetRelativeLocationAndRotation(Location, FRotator(0, Yaw, 0));
	Head->RegisterComponent();
	HeadParts.Add(Head);

	UMaterialInterface* Housing = BodyMaterials.Num() == BodyCount ? BodyMaterials[BodyHousing].Get() : nullptr;
	const bool bHorizontal = Layout == ERoadNetHeadLayout::Horizontal;
	AddPart(Head, CubeMesh, FVector::ZeroVector,
		bHorizontal ? FVector(HousingDepth, HousingLength, HousingWidth) : FVector(HousingDepth, HousingWidth, HousingLength),
		FRotator::ZeroRotator, Housing);

	UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterialPath);
	UMaterialInterface* LampParent = LampMaterial ? LampMaterial.Get() : Basic;
	UMaterialInstanceDynamic* Lamps[3];
	for (int32 i = 0; i < 3; ++i)
	{
		Lamps[i] = LampParent ? UMaterialInstanceDynamic::Create(LampParent, this) : nullptr;
		LampMaterials.Add(Lamps[i]);
	}
	HeadIsNear.Add(bNear);

	/* Both faces: Face = +1 front (+X), -1 back. Red is on each viewer's left (front: +Y, back: -Y) or on top. */
	for (const float Face : { 1.0f, -1.0f })
	{
		const float FaceX = Face * HousingDepth * 0.5f;
		for (int32 i = 0; i < 3; ++i)
		{
			const float Offset = (1 - i) * LampSpacing;
			const FVector Centre = bHorizontal ? FVector(0, Face * Offset, 0) : FVector(0, 0, Offset);

			/* Lamp: a flattened sphere on the face. */
			AddPart(Head, SphereMesh, Centre + FVector(FaceX + Face * LampThickness * 0.25f, 0, 0),
				FVector(LampThickness, LampSize, LampSize), FRotator::ZeroRotator, Lamps[i]);

			/* Long heads: a visor over every lamp. */
			if (!bNear)
			{
				const FVector VisorBase = Centre + FVector(FaceX + Face * VisorDepth * 0.5f, 0, LampSize * 0.5f + 2.0f);
				AddVisor(Head, VisorBase, LampSize + 6.0f, Face, Housing);
			}
		}

		/* Near head: one cap over the top of the whole box. */
		if (bNear)
		{
			const float TopZ = (bHorizontal ? HousingWidth : HousingLength) * 0.5f;
			const float Width = (bHorizontal ? HousingLength : HousingWidth) + 6.0f;
			AddVisor(Head, FVector(FaceX + Face * VisorDepth * 0.5f, 0, TopZ), Width, Face, Housing);
		}
	}
}

void ARoadNetTrafficLight::AddVisor(USceneComponent* Head, const FVector& VisorBase, float Width, float Face, UMaterialInterface* Material)
{
	/* A top plate tilted slightly down, plus two short cheeks. */
	AddPart(Head, CubeMesh, VisorBase, FVector(VisorDepth, Width, VisorThickness), FRotator(Face * -8.0f, 0, 0), Material);
	for (const float Cheek : { 1.0f, -1.0f })
	{
		AddPart(Head, CubeMesh, VisorBase + FVector(0, Cheek * Width * 0.5f, -VisorSideHeight * 0.5f),
			FVector(VisorDepth, VisorThickness, VisorSideHeight), FRotator::ZeroRotator, Material);
	}
}

void ARoadNetTrafficLight::UpdateLamps()
{
	const FLinearColor Colors[3] = { RedColor, YellowColor, GreenColor };
	const bool bOn = LampsOn();
	bShownLampsOn = bOn;

	for (int32 Head = 0; Head < HeadIsNear.Num(); ++Head)
	{
		const int32 Lit = LampIndex(HeadIsNear[Head] ? NearLight : LongLight);
		for (int32 i = 0; i < 3; ++i)
		{
			UMaterialInstanceDynamic* MID = LampMaterials.IsValidIndex(Head * 3 + i) ? LampMaterials[Head * 3 + i].Get() : nullptr;
			if (MID == nullptr) continue;
			const FLinearColor C = (i == Lit && bOn) ? Colors[i] : Colors[i] * OffBrightness;
			MID->SetVectorParameterValue(ColorParamName, FLinearColor(C.R, C.G, C.B, 1.0f));
		}
	}

	if (ShownLongLight != LongLight)
	{
		ShownLongLight = LongLight;
		OnLightChanged.Broadcast(LongLight);
	}
}
