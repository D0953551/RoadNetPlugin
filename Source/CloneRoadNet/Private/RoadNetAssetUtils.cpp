// Copyright KopherBit. All Rights Reserved.

#include "RoadNetAssetUtils.h"
#include "CloneRoadNetModule.h"
#include "RoadNetSurfaceMeshBuilder.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

#if WITH_EDITOR
#include "ProceduralMeshComponent.h"
#include "ProceduralMeshConversion.h"
#include "MeshDescription.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/Material.h"
#include "MaterialDomain.h"
#include "PhysicsEngine/BodySetup.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"
#endif

namespace
{
	/* Engine material with a "Color" vector parameter — placeholder until real materials are assigned. */
	const TCHAR* BasicShapeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	const FName ColorParamName = TEXT("Color");
}

FString RoadNetAssetUtils::SanitizeName(const FString& In)
{
	FString Out = In;
	for (TCHAR& C : Out)
	{
		/* ASCII only: asset / package names must not carry CJK or other non-ASCII characters. */
		if (C > 127 || (!FChar::IsAlnum(C) && C != TEXT('_'))) C = TEXT('_');
	}
	return Out;
}

#if WITH_EDITOR

UMaterialInterface* RoadNetAssetUtils::GetOrCreateColorMaterial(const FString& Folder, const FString& AssetName, const FColor& Color)
{
	const FString PackageName = Folder / AssetName;

	/* Existing instance (possibly re-parented / textured by the user) is kept as-is. */
	if (UMaterialInterface* Existing = LoadObject<UMaterialInterface>(nullptr, *(PackageName + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		return Existing;
	}

	UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterialPath);
	UPackage* Package = CreatePackage(*PackageName);
	if (Parent == nullptr || Package == nullptr) return Parent;

	UMaterialInstanceConstant* MI = NewObject<UMaterialInstanceConstant>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	MI->SetParentEditorOnly(Parent);
	MI->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(ColorParamName), FLinearColor(Color));
	MI->PostEditChange();

	Package->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(MI);
	return MI;
}

UStaticMesh* RoadNetAssetUtils::BakeStaticMesh(const FString& Folder, const FString& AssetName,
	const TArray<const FRoadNetMeshData*>& Sections, const TArray<UMaterialInterface*>& Materials, bool bCollision)
{
	/* Route the buffers through a throwaway procedural component so the engine's BuildMeshDescription does the
	   conversion (same path CloneMeshTool's Bake To StaticMesh uses). It makes one polygon group per unique
	   material, in section order, named after the material — the static material slots must match that. */
	UProceduralMeshComponent* Temp = NewObject<UProceduralMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	TArray<UMaterialInterface*> Slots;
	int32 SectionIndex = 0;
	for (int32 i = 0; i < Sections.Num(); ++i)
	{
		const FRoadNetMeshData* MD = Sections[i];
		if (MD == nullptr || MD->IsEmpty()) continue;
		UMaterialInterface* Material = Materials.IsValidIndex(i) ? Materials[i] : nullptr;
		if (Material == nullptr) Material = UMaterial::GetDefaultMaterial(MD_Surface);
		Temp->CreateMeshSection(SectionIndex, MD->Verts, MD->Tris, MD->Normals, MD->UVs, MD->Colors, MD->Tangents, false);
		Temp->SetMaterial(SectionIndex, Material);
		Slots.AddUnique(Material);
		++SectionIndex;
	}
	FMeshDescription MeshDescription = BuildMeshDescription(Temp);
	Temp->MarkAsGarbage();
	if (SectionIndex == 0 || MeshDescription.Polygons().Num() == 0) return nullptr;

	const FString PackageName = Folder / AssetName;

	/* Re-import overwrites the existing asset in place so references stay valid. */
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *(PackageName + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const bool bNew = (Mesh == nullptr);
	if (bNew)
	{
		UPackage* Package = CreatePackage(*PackageName);
		if (Package == nullptr)
		{
			UE_LOG(LogRoadNet, Warning, TEXT("Bake: could not create package %s."), *PackageName);
			return nullptr;
		}
		Mesh = NewObject<UStaticMesh>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		Mesh->InitResources();
		Mesh->SetLightingGuid();
	}
	else
	{
		Mesh->Modify();
	}

	if (Mesh->GetNumSourceModels() == 0) Mesh->AddSourceModel();
	FStaticMeshSourceModel& SrcModel = Mesh->GetSourceModel(0);
	SrcModel.BuildSettings.bRecomputeNormals = false;
	SrcModel.BuildSettings.bRecomputeTangents = false;
	SrcModel.BuildSettings.bRemoveDegenerates = false;
	SrcModel.BuildSettings.bGenerateLightmapUVs = true;
	SrcModel.BuildSettings.SrcLightmapIndex = 0;
	SrcModel.BuildSettings.DstLightmapIndex = 1;

	Mesh->GetStaticMaterials().Reset();
	for (UMaterialInterface* Slot : Slots)
	{
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Slot, Slot->GetFName(), Slot->GetFName()));
	}
	Mesh->CreateMeshDescription(0, MoveTemp(MeshDescription));
	Mesh->CommitMeshDescription(0);

	/* Collide against the exact triangles. */
	if (bCollision)
	{
		Mesh->CreateBodySetup();
		UBodySetup* BodySetup = Mesh->GetBodySetup();
		BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
		BodySetup->bDoubleSidedGeometry = false;
	}

	Mesh->ImportVersion = EImportStaticMeshVersion::LastVersion;
	Mesh->Build(/*bSilent*/ true);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	if (bNew) FAssetRegistryModule::AssetCreated(Mesh);
	return Mesh;
}

AActor* RoadNetAssetUtils::SpawnGroupActor(UWorld* World, AActor* Parent, const FTransform& Transform,
	const FString& Label, const TArray<FName>& Tags)
{
	if (World == nullptr) return nullptr;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transactional;
	AActor* Group = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (Group == nullptr) return nullptr;

	/* Plain AActor has no root — give it one so children can attach and the group can be moved as a whole. */
	USceneComponent* Root = NewObject<USceneComponent>(Group, TEXT("Root"), RF_Transactional);
	Root->SetMobility(EComponentMobility::Static);
	Group->SetRootComponent(Root);
	Group->AddInstanceComponent(Root);
	Root->RegisterComponent();
	Group->SetActorTransform(Parent ? Parent->GetActorTransform() : Transform);

	Group->SetActorLabel(Label);
	Group->Tags = Tags;
	if (Parent != nullptr)
	{
		Group->AttachToActor(Parent, FAttachmentTransformRules::KeepWorldTransform);
	}
	else
	{
		Group->SetFolderPath(TEXT("RoadNet"));
	}
	return Group;
}

#endif
