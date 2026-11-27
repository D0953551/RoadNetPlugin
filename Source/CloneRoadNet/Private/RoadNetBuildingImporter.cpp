// Copyright KopherBit. All Rights Reserved.

#include "RoadNetBuildingImporter.h"
#include "CloneRoadNetModule.h"
#include "RoadNetAssetUtils.h"
#include "RoadNetSurfaceMeshBuilder.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "EngineUtils.h"

#if WITH_EDITOR
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/CollisionProfile.h"
#include "Components/StaticMeshComponent.h"
#endif

namespace
{
	const TCHAR* BuildingFormat = TEXT("roadnet-ue5-building");
	constexpr int32 MaxFormatVersion = 1;

	const TCHAR* BasicShapeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	const FName ColorParamName = TEXT("Color");
	const FName RoadNetTag = TEXT("RoadNet");
	const FName BuildingTag = TEXT("Building");
	const FName UngroupedId = TEXT("Ungrouped");

	using RoadNetAssetUtils::SanitizeName;

	/* [x, y] or [x, y, z] → vector (z defaults to DefaultZ). */
	bool ReadPoint(const TSharedPtr<FJsonValue>& Value, double DefaultZ, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Value.IsValid() || !Value->TryGetArray(Arr) || Arr->Num() < 2) return false;
		Out = FVector((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber(), Arr->Num() > 2 ? (*Arr)[2]->AsNumber() : DefaultZ);
		return true;
	}

	double GetNumber(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, double Default)
	{
		double V = Default;
		Obj->TryGetNumberField(Field, V);
		return V;
	}

	/* Read a "roadnet-ue5-building" export. Groups come back in file order, with NumBuildings counted from
	   buildings[]; groups only named by a building (or buildings without a group) are appended. */
	bool ParseBuildingFile(const FString& Path, FRoadNetBuildingData& OutData, TArray<FRoadNetBuildingGroup>& OutGroups, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("cannot read '%s'"), *Path);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("'%s' is not valid json"), *Path);
			return false;
		}

		FString Format;
		Root->TryGetStringField(TEXT("format"), Format);
		if (Format != BuildingFormat)
		{
			OutError = FString::Printf(TEXT("format is '%s', expected '%s'"), *Format, BuildingFormat);
			return false;
		}
		const int32 Version = static_cast<int32>(GetNumber(Root, TEXT("format_version"), 1.0));
		if (Version > MaxFormatVersion)
		{
			UE_LOG(LogRoadNet, Warning, TEXT("Building json format_version %d is newer than this plugin (%d) — reading what it can."), Version, MaxFormatVersion);
		}

		Root->TryGetStringField(TEXT("project"), OutData.Project);
		OutData.SourceFile = Path;

		TMap<FName, int32> GroupIndex;
		const TArray<TSharedPtr<FJsonValue>>* GroupArr = nullptr;
		if (Root->TryGetArrayField(TEXT("groups"), GroupArr))
		{
			for (const TSharedPtr<FJsonValue>& Entry : *GroupArr)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;
				FString Id;
				if (!(*Obj)->TryGetStringField(TEXT("id"), Id) || Id.IsEmpty() || GroupIndex.Contains(FName(*Id))) continue;

				FRoadNetBuildingGroup G;
				G.Id = FName(*Id);
				const TArray<TSharedPtr<FJsonValue>>* Offset = nullptr;
				if ((*Obj)->TryGetArrayField(TEXT("offset_cm"), Offset) && Offset->Num() >= 2)
				{
					G.Offset = FVector2D((*Offset)[0]->AsNumber(), (*Offset)[1]->AsNumber());
				}
				GroupIndex.Add(G.Id, OutGroups.Add(G));
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* BuildingArr = nullptr;
		if (!Root->TryGetArrayField(TEXT("buildings"), BuildingArr))
		{
			OutError = TEXT("no buildings[] in the file");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Entry : *BuildingArr)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;

			FRoadNetBuilding B;
			(*Obj)->TryGetStringField(TEXT("id"), B.Id);
			FString Group;
			(*Obj)->TryGetStringField(TEXT("group"), Group);
			B.Group = Group.IsEmpty() ? UngroupedId : FName(*Group);
			B.BaseZ = GetNumber(*Obj, TEXT("base_z_cm"), 0.0);
			B.Height = GetNumber(*Obj, TEXT("height_cm"), 0.0);
			(*Obj)->TryGetStringField(TEXT("height_src"), B.HeightSource);
			B.Floors = static_cast<int32>(GetNumber(*Obj, TEXT("floors"), 0.0));

			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			if ((*Obj)->TryGetArrayField(TEXT("footprint_cm"), Points))
			{
				for (const TSharedPtr<FJsonValue>& P : *Points)
				{
					FVector V;
					if (ReadPoint(P, B.BaseZ, V)) B.Footprint.Add(V);
				}
			}
			if (B.Footprint.Num() < 3 || B.Height <= 0.0f)
			{
				UE_LOG(LogRoadNet, Warning, TEXT("Building '%s' skipped: %d footprint point(s), height %.0f cm."), *B.Id, B.Footprint.Num(), B.Height);
				continue;
			}

			int32* Index = GroupIndex.Find(B.Group);
			if (Index == nullptr)
			{
				FRoadNetBuildingGroup G;
				G.Id = B.Group;
				Index = &GroupIndex.Add(B.Group, OutGroups.Add(G));
			}
			++OutGroups[*Index].NumBuildings;
			OutData.Buildings.Add(MoveTemp(B));
		}
		return true;
	}
}

ARoadNetBuildingImporter::ARoadNetBuildingImporter()
{
	PrimaryActorTick.bCanEverTick = false;
	bIsEditorOnlyActor = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	PreviewMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PreviewMesh"));
	PreviewMesh->SetupAttachment(SceneRoot);
	PreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PreviewMesh->bUseAsyncCooking = true;
}

void ARoadNetBuildingImporter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildPreview();
}

const FRoadNetBuildingGroup* ARoadNetBuildingImporter::FindGroup(FName Id) const
{
	return Groups.FindByPredicate([Id](const FRoadNetBuildingGroup& G) { return G.Id == Id; });
}

FColor ARoadNetBuildingImporter::GroupColor(int32 Index)
{
	/* Golden-ratio hue steps keep neighbouring group indices apart. */
	const float Hue = FMath::Fmod(Index * 0.618034f, 1.0f) * 360.0f;
	return FLinearColor(Hue, 0.45f, 0.9f).HSVToLinearRGB().ToFColor(true);
}

float ARoadNetBuildingImporter::TopZ(const FRoadNetBuilding& Building) const
{
	return Building.BaseZ + Building.Height * HeightScale;
}

FName ARoadNetBuildingImporter::ProjectTag() const
{
	return FName(*(TEXT("RoadNet_") + SanitizeName(Data.Project)));
}

FString ARoadNetBuildingImporter::ProjectFolder() const
{
	return (OutputPath.IsEmpty() ? FString(TEXT("/Game/RoadNet")) : OutputPath) / SanitizeName(Data.Project);
}

void ARoadNetBuildingImporter::LoadJson()
{
	FString Path = BuildingJsonFile.FilePath;
	if (FPaths::IsRelative(Path))
	{
		Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Path);
	}

	FRoadNetBuildingData NewData;
	TArray<FRoadNetBuildingGroup> NewGroups;
	FString Error;
	if (!ParseBuildingFile(Path, NewData, NewGroups, Error))
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Load Json failed: %s"), *GetName(), *Error);
		return;
	}

	/* Re-loading keeps which groups were switched off. */
	for (FRoadNetBuildingGroup& G : NewGroups)
	{
		if (const FRoadNetBuildingGroup* Old = FindGroup(G.Id)) G.bEnabled = Old->bEnabled;
	}

	Modify();
	Data = MoveTemp(NewData);
	Groups = MoveTemp(NewGroups);
	PreviewMaterials.Reset();
	bShowPreview = true;

	int32 NumLidar = 0;
	float MaxHeight = 0.0f;
	for (const FRoadNetBuilding& B : Data.Buildings)
	{
		if (B.HeightSource.StartsWith(TEXT("LiDAR"))) ++NumLidar;
		MaxHeight = FMath::Max(MaxHeight, B.Height);
	}
	UE_LOG(LogRoadNet, Log, TEXT("[%s] Loaded project '%s': %d buildings in %d groups (%d LiDAR heights, tallest %.1f m)."),
		*GetName(), *Data.Project, Data.Buildings.Num(), Groups.Num(), NumLidar, MaxHeight / 100.0f);

	RebuildPreview();
}

void ARoadNetBuildingImporter::EnableAllGroups()
{
	Modify();
	for (FRoadNetBuildingGroup& G : Groups) G.bEnabled = true;
	RebuildPreview();
}

void ARoadNetBuildingImporter::DisableAllGroups()
{
	Modify();
	for (FRoadNetBuildingGroup& G : Groups) G.bEnabled = false;
	RebuildPreview();
}

void ARoadNetBuildingImporter::RebuildPreview()
{
	if (PreviewMesh == nullptr) return;
	PreviewMesh->ClearAllMeshSections();
	if (!bShowPreview || Data.IsEmpty()) return;

	/* One section per enabled group, built in actor space (= map space at the origin). */
	TMap<FName, FRoadNetMeshData> ByGroup;
	for (const FRoadNetBuilding& B : Data.Buildings)
	{
		const FRoadNetBuildingGroup* G = FindGroup(B.Group);
		if (G == nullptr || !G->bEnabled) continue;
		FRoadNetMeshData& MD = ByGroup.FindOrAdd(B.Group);
		if (!RoadNetSurfaceMeshBuilder::BuildPrism(B.Footprint, B.BaseZ, TopZ(B), FVector::ZeroVector, FColor::White, MD, &MD))
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Building '%s' could not be triangulated."), *GetName(), *B.Id);
		}
	}

	UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterialPath);
	int32 Section = 0;
	for (int32 GroupIdx = 0; GroupIdx < Groups.Num(); ++GroupIdx)
	{
		const FRoadNetBuildingGroup& G = Groups[GroupIdx];
		const FRoadNetMeshData* MD = ByGroup.Find(G.Id);
		if (MD == nullptr || MD->IsEmpty()) continue;

		PreviewMesh->CreateMeshSection(Section, MD->Verts, MD->Tris, MD->Normals, MD->UVs, MD->Colors, MD->Tangents, /*bCreateCollision*/ false);
		if (Parent != nullptr)
		{
			TObjectPtr<UMaterialInstanceDynamic>& MID = PreviewMaterials.FindOrAdd(G.Id);
			if (MID == nullptr) MID = UMaterialInstanceDynamic::Create(Parent, this);
			MID->SetVectorParameterValue(ColorParamName, FLinearColor(GroupColor(GroupIdx)));
			PreviewMesh->SetMaterial(Section, MID);
		}
		++Section;
	}
}

void ARoadNetBuildingImporter::ClearGeneratedActors()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr || Data.Project.IsEmpty()) return;

	const FName Tag = ProjectTag();
	TArray<AActor*> ToDelete;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (*It != this && It->Tags.Contains(RoadNetTag) && It->Tags.Contains(Tag) && It->Tags.Contains(BuildingTag)) ToDelete.Add(*It);
	}
	for (AActor* A : ToDelete)
	{
		World->EditorDestroyActor(A, /*bShouldModifyLevel*/ true);
	}
	if (ToDelete.Num() > 0)
	{
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Removed %d generated building actor(s) of '%s'."), *GetName(), ToDelete.Num(), *Data.Project);
	}
#endif
}

void ARoadNetBuildingImporter::GenerateBuildings()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr) return;
	if (Data.IsEmpty())
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Generate: nothing loaded — pick BuildingJsonFile and press Load Json first."), *GetName());
		return;
	}

	ClearGeneratedActors();

	const FName ProjTag = ProjectTag();
	const FString Folder = ProjectFolder();
	const FString MeshFolder = Folder / BuildingTag.ToString();

	UMaterialInterface* Wall = WallMaterial.IsNull() ? nullptr : WallMaterial.LoadSynchronous();
	if (Wall == nullptr) Wall = RoadNetAssetUtils::GetOrCreateColorMaterial(Folder / TEXT("Materials"), TEXT("MI_Building_Wall"), WallColor);
	UMaterialInterface* Roof = RoofMaterial.IsNull() ? nullptr : RoofMaterial.LoadSynchronous();
	if (Roof == nullptr) Roof = RoadNetAssetUtils::GetOrCreateColorMaterial(Folder / TEXT("Materials"), TEXT("MI_Building_Roof"), RoofColor);

	AActor* RootActor = RoadNetAssetUtils::SpawnGroupActor(World, nullptr, GetActorTransform(),
		TEXT("RoadNet_") + SanitizeName(Data.Project) + TEXT("_Building"), { RoadNetTag, ProjTag, BuildingTag });
	if (RootActor == nullptr) return;

	/* Bake one mesh around Pivot (map space) and place it; false when nothing could be built. */
	auto BakeAndSpawn = [&](const TArray<const FRoadNetBuilding*>& Buildings, const FVector& Pivot, const FString& AssetFolder,
		const FString& Name, const TArray<FName>& ActorTags, AActor* Parent) -> bool
	{
		FRoadNetMeshData RoofMD, WallMD;
		for (const FRoadNetBuilding* B : Buildings)
		{
			if (!RoadNetSurfaceMeshBuilder::BuildPrism(B->Footprint, B->BaseZ, TopZ(*B), Pivot, FColor::White, RoofMD, &WallMD))
			{
				UE_LOG(LogRoadNet, Warning, TEXT("[%s] Generate: building '%s' could not be triangulated — skipped."), *GetName(), *B->Id);
			}
		}
		UStaticMesh* Mesh = RoadNetAssetUtils::BakeStaticMesh(AssetFolder, TEXT("SM_Building_") + Name, { &WallMD, &RoofMD }, { Wall, Roof }, bCollision);
		if (Mesh == nullptr) return false;

		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(Pivot) * GetActorTransform(), Params);
		if (Actor == nullptr) return false;

		UStaticMeshComponent* SMC = Actor->GetStaticMeshComponent();
		SMC->SetMobility(EComponentMobility::Static);
		SMC->SetStaticMesh(Mesh);
		SMC->SetCollisionProfileName(bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		Actor->SetActorLabel(TEXT("Building_") + Name);
		Actor->Tags = ActorTags;
		Actor->AttachToActor(Parent, FAttachmentTransformRules::KeepWorldTransform);
		return true;
	};

	TMap<FName, TArray<const FRoadNetBuilding*>> ByGroup;
	for (const FRoadNetBuilding& B : Data.Buildings) ByGroup.FindOrAdd(B.Group).Add(&B);

	int32 NumActors = 0;
	int32 NumBuildings = 0;
	int32 NumFailed = 0;
	for (const FRoadNetBuildingGroup& G : Groups)
	{
		const TArray<const FRoadNetBuilding*>* List = ByGroup.Find(G.Id);
		if (!G.bEnabled || List == nullptr) continue;

		const FString GroupName = SanitizeName(G.Id.ToString());
		const TArray<FName> GroupTags = { RoadNetTag, ProjTag, BuildingTag, G.Id };

		if (Unit == ERoadNetBuildingUnit::Group)
		{
			FBox2D Box(ForceInit);
			for (const FRoadNetBuilding* B : *List)
			{
				for (const FVector& P : B->Footprint) Box += FVector2D(P.X, P.Y);
			}
			const FVector Pivot(Box.GetCenter().X, Box.GetCenter().Y, 0.0);
			if (BakeAndSpawn(*List, Pivot, MeshFolder, GroupName, GroupTags, RootActor))
			{
				++NumActors;
				NumBuildings += List->Num();
			}
			else
			{
				++NumFailed;
			}
		}
		else
		{
			AActor* GroupParent = RoadNetAssetUtils::SpawnGroupActor(World, RootActor, GetActorTransform(), G.Id.ToString(), GroupTags);
			for (const FRoadNetBuilding* B : *List)
			{
				TArray<FName> BuildingTags = GroupTags;
				BuildingTags.AddUnique(FName(*B->Id));
				if (BakeAndSpawn({ B }, RoadNetSurfaceMeshBuilder::ComputePivot(B->Footprint), MeshFolder / GroupName,
					SanitizeName(B->Id), BuildingTags, GroupParent ? GroupParent : RootActor))
				{
					++NumActors;
					++NumBuildings;
				}
				else
				{
					++NumFailed;
				}
			}
		}
	}

	/* The meshes replace the preview (both visible would z-fight). */
	bShowPreview = false;
	RebuildPreview();

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Generated %d building(s) as %d actor(s) into %s (%d failed). Save All to keep the new assets."),
		*GetName(), NumBuildings, NumActors, *MeshFolder, NumFailed);
#else
	UE_LOG(LogRoadNet, Warning, TEXT("[%s] GenerateBuildings is editor-only."), *GetName());
#endif
}
