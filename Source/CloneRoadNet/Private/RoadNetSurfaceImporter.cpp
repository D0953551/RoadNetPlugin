// Copyright KopherBit. All Rights Reserved.

#include "RoadNetSurfaceImporter.h"
#include "CloneRoadNetModule.h"
#include "RoadNetSurfaceParser.h"
#include "RoadNetSurfaceMeshBuilder.h"
#include "RoadNetSurfacePiece.h"
#include "RoadNetMarking.h"
#include "RoadNetMarkingBuilder.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "EngineUtils.h"

#if WITH_EDITOR
#include "ProceduralMeshConversion.h"
#include "MeshDescription.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/CollisionProfile.h"
#include "Components/StaticMeshComponent.h"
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
	const FName RoadNetTag = TEXT("RoadNet");
	const FName MarkingTag = TEXT("Marking");
	const FString CrosswalkBaseMaterialName = TEXT("MI_Marking_CrosswalkBase");

	/* Default surface materials (assigned per category; empty categories get generated colour instances). */
	const TCHAR* AsphaltMaterialPath = TEXT("/CloneRoadNet/Materials/Road/Asphalt1_Road.Asphalt1_Road");
	const TCHAR* GreenPaintMaterialPath = TEXT("/CloneRoadNet/Materials/Sidewalk/Sidewalk_Green.Sidewalk_Green");

	FRoadNetCategorySetting MakeCategory(const TCHAR* Category, std::initializer_list<const TCHAR*> Labels,
		const TCHAR* SegClass, float Height, bool bWalls, bool bCollision, const TCHAR* MaterialPath = nullptr)
	{
		FRoadNetCategorySetting S;
		S.Category = FName(Category);
		for (const TCHAR* L : Labels) S.Labels.Add(FName(L));
		S.SegClass = SegClass ? FName(SegClass) : NAME_None;
		S.Height = Height;
		S.bWalls = bWalls;
		S.bCollision = bCollision;
		if (MaterialPath) S.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(MaterialPath));
		return S;
	}

	/* Default categories (heights in cm). Pavement = raised tiled walkway with curb; Sidewalk = green walkway painted
	   on the road (tiny lift against z-fighting); House = flat footprint for placing buildings, no collision. */
	TArray<FRoadNetCategorySetting> MakeDefaultCategories()
	{
		return {
			MakeCategory(TEXT("Road"),     { TEXT("1Lanes"), TEXT("2Lanes"), TEXT("4Lanes"), TEXT("Bus_Standby") }, TEXT("Road"), 0.0f, false, true, AsphaltMaterialPath),
			MakeCategory(TEXT("Junction"), { TEXT("Intersection") }, TEXT("Road"),     0.0f,  false, true, AsphaltMaterialPath),
			MakeCategory(TEXT("Pavement"), { TEXT("Pavement") },     TEXT("Sidewalk"), 15.0f, true,  true),
			MakeCategory(TEXT("Sidewalk"), { TEXT("Sidewalk") },     TEXT("Sidewalk"), 0.5f,  false, true, GreenPaintMaterialPath),
			MakeCategory(TEXT("Park"),     { TEXT("Park") },         TEXT("Terrain"),  5.0f,  true,  true),
			MakeCategory(TEXT("House"),    { TEXT("House") },        nullptr,          2.0f,  true,  false),
		};
	}

	/* Asset / actor names: keep letters, digits and underscores. */
	FString SanitizeName(const FString& In)
	{
		FString Out = In;
		for (TCHAR& C : Out)
		{
			if (!FChar::IsAlnum(C) && C != TEXT('_')) C = TEXT('_');
		}
		return Out;
	}

	/* CloneSegManager classifies by StaticMesh NAME (substring), so the seg class leads the name:
	   SM_Road_R3, SM_Road_Junction_R1, SM_Sidewalk_Pavement_R39, SM_Terrain_Park_R48, SM_House_R19. */
	FString MeshAssetName(const FRoadNetCategorySetting& Cat, const FString& PolyId)
	{
		const FString CatName = Cat.Category.ToString();
		const FString Seg = Cat.SegClass.IsNone() ? FString() : Cat.SegClass.ToString();
		const FString Prefix = (Seg.IsEmpty() || Seg == CatName) ? CatName : (Seg + TEXT("_") + CatName);
		return SanitizeName(FString::Printf(TEXT("SM_%s_%s"), *Prefix, *PolyId));
	}

	/* Markings: SM_<SegClass>_<Id> (SM_LaneLineDashed_M71, SM_Crosswalk_M4); unknown kinds SM_Marking_<kind>_<Id>. */
	FString MarkingAssetName(FName Kind, const FString& Id)
	{
		const FName Seg = RoadNetMarkingBuilder::SegClassForKind(Kind);
		const FString Prefix = Seg.IsNone() ? (TEXT("Marking_") + Kind.ToString()) : Seg.ToString();
		return SanitizeName(FString::Printf(TEXT("SM_%s_%s"), *Prefix, *Id));
	}

	/* Category material if one is assigned and loads, else null. */
	UMaterialInterface* LoadCategoryMaterial(const FRoadNetCategorySetting& Cat)
	{
		return Cat.Material.IsNull() ? nullptr : Cat.Material.LoadSynchronous();
	}

	/* Append B to A (same vertex layout). */
	void AppendMesh(FRoadNetMeshData& A, const FRoadNetMeshData& B)
	{
		const int32 Offset = A.Verts.Num();
		A.Verts.Append(B.Verts);
		A.Normals.Append(B.Normals);
		A.UVs.Append(B.UVs);
		A.Colors.Append(B.Colors);
		A.Tangents.Append(B.Tangents);
		for (const int32 T : B.Tris) A.Tris.Add(T + Offset);
	}

	/* Numeric part of a RoadNet point id ("p123" → 123), or -1. */
	int32 PointIdNumber(FName Id)
	{
		const FString S = Id.ToString();
		if (S.Len() < 2 || (S[0] != TEXT('p') && S[0] != TEXT('P')) || !S.Mid(1).IsNumeric()) return -1;
		return FCString::Atoi(*S.Mid(1));
	}
}

ARoadNetSurfaceImporter::ARoadNetSurfaceImporter()
{
	PrimaryActorTick.bCanEverTick = false;
	bIsEditorOnlyActor = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	PreviewMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PreviewMesh"));
	PreviewMesh->SetupAttachment(SceneRoot);
	PreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PreviewMesh->bUseAsyncCooking = true;

	Categories = MakeDefaultCategories();
	CrosswalkBaseMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(GreenPaintMaterialPath));
}

void ARoadNetSurfaceImporter::ResetCategoriesToDefaults()
{
	Modify();
	Categories = MakeDefaultCategories();
	CrosswalkBaseMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(GreenPaintMaterialPath));
	RebuildPreview();
	UE_LOG(LogRoadNet, Log, TEXT("[%s] Categories and crosswalk base material reset to the defaults."), *GetName());
}

void ARoadNetSurfaceImporter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildPreview();
}

const FRoadNetCategorySetting& ARoadNetSurfaceImporter::ResolveCategory(FName Label) const
{
	for (const FRoadNetCategorySetting& Cat : Categories)
	{
		if (Cat.Labels.Contains(Label)) return Cat;
	}
	static const FRoadNetCategorySetting Other = MakeCategory(TEXT("Other"), {}, nullptr, 0.0f, false, true);
	return Other;
}

FColor ARoadNetSurfaceImporter::LabelColor(FName Label) const
{
	const FRoadNetSurfaceLabel* L = Data.FindLabel(Label);
	return L ? L->Color : FColor::White;
}

FColor ARoadNetSurfaceImporter::MarkingColor(FName ColorName) const
{
	if (const FColor* Found = Data.MarkingColors.Find(ColorName)) return *Found;
	if (ColorName == TEXT("yellow")) return FColor(0xFF, 0xC8, 0x00);
	if (ColorName == TEXT("red")) return FColor(0xE8, 0x26, 0x2B);
	return FColor(0xF4, 0xF4, 0xF4);
}

TArray<ARoadNetMarking*> ARoadNetSurfaceImporter::GatherMarkings() const
{
	TArray<ARoadNetMarking*> Markings;
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ARoadNetMarking> It(World); It; ++It)
		{
			if (It->Project == Data.Project) Markings.Add(*It);
		}
	}
	return Markings;
}

FName ARoadNetSurfaceImporter::ProjectTag() const
{
	return FName(*(TEXT("RoadNet_") + SanitizeName(Data.Project)));
}

FString ARoadNetSurfaceImporter::ProjectFolder() const
{
	return (OutputPath.IsEmpty() ? FString(TEXT("/Game/RoadNet")) : OutputPath) / SanitizeName(Data.Project);
}

TArray<ARoadNetSurfacePiece*> ARoadNetSurfaceImporter::GatherPieces() const
{
	TArray<ARoadNetSurfacePiece*> Pieces;
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ARoadNetSurfacePiece> It(World); It; ++It)
		{
			if (It->Project == Data.Project) Pieces.Add(*It);
		}
	}
	return Pieces;
}

void ARoadNetSurfaceImporter::LoadJson()
{
	FString Path = SurfaceJsonFile.FilePath;
	if (FPaths::IsRelative(Path))
	{
		Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Path);
	}

	FRoadNetSurfaceData NewData;
	FString Error;
	if (!RoadNetSurfaceParser::LoadFromFile(Path, NewData, Error))
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Load Json failed: %s"), *GetName(), *Error);
		return;
	}

	Modify();
	Data = MoveTemp(NewData);
	PreviewMaterials.Reset();
	bShowPreview = true;

	/* Report labels that no category claims — they are built flat into "Other". */
	TSet<FName> Unmapped;
	for (const FRoadNetSurfacePolygon& Poly : Data.Polygons)
	{
		if (ResolveCategory(Poly.Label).Category == TEXT("Other")) Unmapped.Add(Poly.Label);
	}
	for (const FName& L : Unmapped)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Label '%s' is not in any category — built flat into 'Other'."), *GetName(), *L.ToString());
	}

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Loaded project '%s': %d polygons, %d labels, %d markings."),
		*GetName(), *Data.Project, Data.Polygons.Num(), Data.Labels.Num(), Data.Markings.Num());

	RebuildPreview();
}

UMaterialInterface* ARoadNetSurfaceImporter::GetPreviewMaterial(FName Key, const FColor& Color)
{
	UMaterialInstanceDynamic* MID = nullptr;
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = PreviewMaterials.Find(Key))
	{
		MID = Found->Get();
	}
	else
	{
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, BasicShapeMaterialPath);
		if (Parent == nullptr) return nullptr;
		MID = UMaterialInstanceDynamic::Create(Parent, this);
		PreviewMaterials.Add(Key, MID);
	}
	MID->SetVectorParameterValue(ColorParamName, FLinearColor(Color)); /* FColor (sRGB) → linear */
	return MID;
}

void ARoadNetSurfaceImporter::AddMarkingsToPreview(int32& Section)
{
	/* Merged per paint colour — 139 markings would otherwise be 139+ sections. */
	TMap<FName, FRoadNetMeshData> PaintByColor;
	FRoadNetMeshData Bases;
	const FColor BaseColor = CrosswalkBaseColor;

	TArray<FRoadNetMarkingShape> Shapes;
	RoadNetMarkingBuilder::MakeShapes(Data.Markings, CrosswalkDefaults, GridDefaults, Shapes);
	for (const FRoadNetMarkingShape& Shape : Shapes)
	{
		FRoadNetMeshData Paint;
		FRoadNetMeshData Base;
		if (!RoadNetMarkingBuilder::BuildShape(Shape, MarkingHeight, MarkingColor(Shape.Color), BaseColor, Paint, Base))
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Marking '%s' (%s) produced no geometry."), *GetName(), *Shape.Id, *Shape.Kind.ToString());
			continue;
		}
		AppendMesh(PaintByColor.FindOrAdd(Shape.Color), Paint);
		AppendMesh(Bases, Base);
	}

	auto AddSection = [this, &Section](const FRoadNetMeshData& MD, UMaterialInterface* Material)
	{
		if (MD.IsEmpty()) return;
		PreviewMesh->CreateMeshSection(Section, MD.Verts, MD.Tris, MD.Normals, MD.UVs, MD.Colors, MD.Tangents, /*bCreateCollision*/ false);
		PreviewMesh->SetMaterial(Section, Material);
		++Section;
	};
	UMaterialInterface* BaseMaterial = CrosswalkBaseMaterial.IsNull() ? nullptr : CrosswalkBaseMaterial.LoadSynchronous();
	AddSection(Bases, BaseMaterial ? BaseMaterial : GetPreviewMaterial(TEXT("Marking_CrosswalkBase"), BaseColor));
	for (const TPair<FName, FRoadNetMeshData>& Pair : PaintByColor)
	{
		AddSection(Pair.Value, GetPreviewMaterial(FName(*(TEXT("Marking_") + Pair.Key.ToString())), MarkingColor(Pair.Key)));
	}
}

void ARoadNetSurfaceImporter::RebuildPreview()
{
	if (PreviewMesh == nullptr) return;
	PreviewMesh->ClearAllMeshSections();
	if (!bShowPreview) return;

	/* One section per polygon, built in actor space (= map space when the actor sits at the origin). */
	int32 Section = 0;
	for (const FRoadNetSurfacePolygon& Poly : Data.Polygons)
	{
		const FRoadNetCategorySetting& Cat = ResolveCategory(Poly.Label);
		if (!Cat.bEnabled) continue;

		FRoadNetMeshData MD;
		if (!RoadNetSurfaceMeshBuilder::BuildPolygon(Poly.Points, Cat.Height, Cat.bWalls, FVector::ZeroVector, LabelColor(Poly.Label), MD))
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Polygon '%s' could not be triangulated."), *GetName(), *Poly.Id);
			continue;
		}
		PreviewMesh->CreateMeshSection(Section, MD.Verts, MD.Tris, MD.Normals, MD.UVs, MD.Colors, MD.Tangents, /*bCreateCollision*/ false);
		UMaterialInterface* CatMaterial = LoadCategoryMaterial(Cat);
		PreviewMesh->SetMaterial(Section, CatMaterial ? CatMaterial : GetPreviewMaterial(Poly.Label, LabelColor(Poly.Label)));
		++Section;
	}

	if (bImportMarkings)
	{
		AddMarkingsToPreview(Section);
	}
}

void ARoadNetSurfaceImporter::ClearGeneratedActors()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr || Data.Project.IsEmpty()) return;

	const FName Tag = ProjectTag();
	TArray<AActor*> ToDelete;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (*It != this && It->Tags.Contains(RoadNetTag) && It->Tags.Contains(Tag)) ToDelete.Add(*It);
	}
	for (AActor* A : ToDelete)
	{
		World->EditorDestroyActor(A, /*bShouldModifyLevel*/ true);
	}
	if (ToDelete.Num() > 0)
	{
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Removed %d generated actor(s) of '%s'."), *GetName(), ToDelete.Num(), *Data.Project);
	}
#endif
}

void ARoadNetSurfaceImporter::CreateEditablePieces()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr) return;
	if (Data.Polygons.Num() == 0)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Create: nothing loaded — pick SurfaceJsonFile and press Load Json first."), *GetName());
		return;
	}

	ClearGeneratedActors();

	const FName ProjTag = ProjectTag();
	AActor* RootActor = SpawnGroupActor(nullptr, TEXT("RoadNet_") + SanitizeName(Data.Project), { RoadNetTag, ProjTag });
	if (RootActor == nullptr) return;

	TMap<FName, AActor*> CategoryActors;
	int32 NumCreated = 0;

	for (int32 Index = 0; Index < Data.Polygons.Num(); ++Index)
	{
		FRoadNetSurfacePolygon Poly = Data.Polygons[Index];
		const FRoadNetCategorySetting& Cat = ResolveCategory(Poly.Label);
		if (!Cat.bEnabled) continue;
		if (Poly.Id.IsEmpty()) Poly.Id = FString::Printf(TEXT("P%d"), Index);

		AActor*& CategoryActor = CategoryActors.FindOrAdd(Cat.Category);
		if (CategoryActor == nullptr)
		{
			CategoryActor = SpawnGroupActor(RootActor, Cat.Category.ToString(), { RoadNetTag, ProjTag, Cat.Category });
		}

		/* Piece origin at the polygon's pivot (map space → world through this importer's transform). */
		const FVector Pivot = RoadNetSurfaceMeshBuilder::ComputePivot(Poly.Points);
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		ARoadNetSurfacePiece* Piece = World->SpawnActor<ARoadNetSurfacePiece>(ARoadNetSurfacePiece::StaticClass(),
			FTransform(Pivot) * GetActorTransform(), Params);
		if (Piece == nullptr) continue;

		UMaterialInterface* Material = LoadCategoryMaterial(Cat);
		if (Material == nullptr) Material = GetOrCreateLabelMaterial(ProjectFolder() / TEXT("Materials"), Poly.Label);
		Piece->InitFromPolygon(Data.Project, Poly, Cat, LabelColor(Poly.Label), Material, GetActorTransform());

		Piece->SetActorLabel(FString::Printf(TEXT("%s_%s"), *Cat.Category.ToString(), *Poly.Id));
		Piece->Tags = { RoadNetTag, ProjTag, Cat.Category };
		Piece->Tags.AddUnique(Poly.Label);
		Piece->Tags.AddUnique(FName(*Poly.Id));
		if (!Cat.SegClass.IsNone()) Piece->Tags.AddUnique(Cat.SegClass);
		Piece->AttachToActor(CategoryActor, FAttachmentTransformRules::KeepWorldTransform);
		++NumCreated;
	}

	const int32 NumMarkings = bImportMarkings ? CreateMarkings(RootActor) : 0;

	/* The pieces replace the preview (both visible would z-fight). */
	bShowPreview = false;
	RebuildPreview();

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Created %d editable piece(s) and %d marking(s) for '%s'."), *GetName(), NumCreated, NumMarkings, *Data.Project);
#else
	UE_LOG(LogRoadNet, Warning, TEXT("[%s] CreateEditablePieces is editor-only."), *GetName());
#endif
}

void ARoadNetSurfaceImporter::ExportJson()
{
	const TArray<ARoadNetSurfacePiece*> Pieces = GatherPieces();
	const TArray<ARoadNetMarking*> MarkingActors = GatherMarkings();
	if (Pieces.Num() == 0 && MarkingActors.Num() == 0)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Export: no pieces or markings of '%s' in this level — Create Editable Pieces first."), *GetName(), *Data.Project);
		return;
	}
	if (Data.SourceFile.IsEmpty() || !FPaths::FileExists(Data.SourceFile))
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Export: source json '%s' not found — Load Json again."), *GetName(), *Data.SourceFile);
		return;
	}

	/* New points get the next free RoadNet id (p<n>), continuing after the highest id in use. */
	int32 MaxId = 0;
	for (const FRoadNetSurfacePolygon& Poly : Data.Polygons)
	{
		for (const FName& Id : Poly.PointIds) MaxId = FMath::Max(MaxId, PointIdNumber(Id));
	}
	TArray<FRoadNetSurfacePolygon> Edited;
	for (ARoadNetSurfacePiece* Piece : Pieces)
	{
		FRoadNetSurfacePolygon Poly;
		Piece->GetMapPolygon(Poly);
		for (const FName& Id : Poly.PointIds) MaxId = FMath::Max(MaxId, PointIdNumber(Id));
		Edited.Add(MoveTemp(Poly));
	}
	int32 NumNewIds = 0;
	for (int32 p = 0; p < Pieces.Num(); ++p)
	{
		for (int32 i = 0; i < Edited[p].PointIds.Num(); ++i)
		{
			if (!Edited[p].PointIds[i].IsNone()) continue;
			const FName NewId(*FString::Printf(TEXT("p%d"), ++MaxId));
			Edited[p].PointIds[i] = NewId;
			Pieces[p]->AssignPointId(i, NewId);
			++NumNewIds;
		}
	}

	FString Target = ExportJsonFile.FilePath;
	if (Target.IsEmpty())
	{
		Target = Data.SourceFile;
	}
	else if (FPaths::IsRelative(Target))
	{
		Target = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Target);
	}
	if (FPaths::IsSamePath(Target, Data.SourceFile))
	{
		const FString Backup = Data.SourceFile + TEXT(".bak");
		IFileManager::Get().Copy(*Backup, *Data.SourceFile, /*Replace*/ true);
		UE_LOG(LogRoadNet, Log, TEXT("[%s] Export: backup written to %s"), *GetName(), *Backup);
	}

	/* Markings: regenerate their boxes; the extra ids of a chained dashed line are merged into its first id. */
	TArray<FRoadNetMarkingData> EditedMarkings;
	TSet<FString> RemovedMarkingIds;
	for (ARoadNetMarking* Actor : MarkingActors)
	{
		FRoadNetMarkingShape Shape;
		Actor->GetMapShape(Shape);
		FRoadNetMarkingData M;
		M.Id = Shape.Id;
		M.Kind = Shape.Kind;
		M.Color = Shape.Color;
		M.WidthCm = (Shape.Shape == ERoadNetMarkingShape::Line) ? Shape.Line.Width : 0.0f;
		RoadNetMarkingBuilder::ShapeToBoxes(Shape, Shape.JsonZ, M.Boxes);
		if (M.Boxes.Num() == 0)
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Export: marking '%s' has no usable shape — left unchanged."), *GetName(), *M.Id);
			continue;
		}
		for (const FString& Id : Shape.SourceIds)
		{
			if (Id != Shape.Id) RemovedMarkingIds.Add(Id);
		}
		EditedMarkings.Add(MoveTemp(M));
	}

	FString Error;
	if (!RoadNetSurfaceParser::WriteEdits(Data.SourceFile, Target, Edited, EditedMarkings, RemovedMarkingIds, Error))
	{
		UE_LOG(LogRoadNet, Error, TEXT("[%s] Export failed: %s"), *GetName(), *Error);
		return;
	}

	/* Keep the importer's copy in sync so the preview / a later Create shows the edited shapes. */
	Modify();
	for (const FRoadNetSurfacePolygon& E : Edited)
	{
		if (FRoadNetSurfacePolygon* Poly = Data.Polygons.FindByPredicate([&E](const FRoadNetSurfacePolygon& P) { return P.Id == E.Id; }))
		{
			Poly->Points = E.Points;
			Poly->PointIds = E.PointIds;
		}
	}
	Data.Markings.RemoveAll([&RemovedMarkingIds](const FRoadNetMarkingData& M) { return RemovedMarkingIds.Contains(M.Id); });
	for (const FRoadNetMarkingData& E : EditedMarkings)
	{
		if (FRoadNetMarkingData* M = Data.Markings.FindByPredicate([&E](const FRoadNetMarkingData& D) { return D.Id == E.Id; }))
		{
			M->Boxes = E.Boxes;
			if (E.WidthCm > 0.0f) M->WidthCm = E.WidthCm;
		}
	}
	for (ARoadNetMarking* Actor : MarkingActors)
	{
		if (Actor->SourceIds.Num() > 1)
		{
			Actor->Modify();
			Actor->SourceIds = { Actor->MarkingId };
		}
	}
	Data.SourceFile = Target;
	RebuildPreview();

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Exported %d polygon(s) (%d new point id(s)) and %d marking(s) (%d merged away) to %s"),
		*GetName(), Edited.Num(), NumNewIds, EditedMarkings.Num(), RemovedMarkingIds.Num(), *Target);
}

void ARoadNetSurfaceImporter::FinalizeToStaticMesh()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (World == nullptr) return;

	const TArray<ARoadNetSurfacePiece*> Pieces = GatherPieces();
	if (Pieces.Num() == 0 && GatherMarkings().Num() == 0)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("[%s] Finalize: no pieces or markings of '%s' in this level."), *GetName(), *Data.Project);
		return;
	}

	int32 NumBaked = 0;
	int32 NumFailed = 0;
	for (ARoadNetSurfacePiece* Piece : Pieces)
	{
		FRoadNetSurfacePolygon Poly;
		Piece->GetMapPolygon(Poly);
		const FRoadNetCategorySetting& Cat = Piece->CategorySetting;
		const FVector Pivot = RoadNetSurfaceMeshBuilder::ComputePivot(Poly.Points);

		FRoadNetMeshData MD;
		if (!RoadNetSurfaceMeshBuilder::BuildPolygon(Poly.Points, Cat.Height, Cat.bWalls, Pivot, Piece->Color, MD))
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Finalize: piece '%s' could not be triangulated — kept as a piece."), *GetName(), *Poly.Id);
			++NumFailed;
			continue;
		}

		UMaterialInterface* Material = Piece->Material ? Piece->Material.Get() : GetOrCreateLabelMaterial(ProjectFolder() / TEXT("Materials"), Poly.Label);
		UStaticMesh* Mesh = BakeMeshAsset(ProjectFolder() / Cat.Category.ToString(), MeshAssetName(Cat, Poly.Id), { &MD }, { Material }, Cat.bCollision);
		if (Mesh == nullptr)
		{
			++NumFailed;
			continue;
		}

		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		AStaticMeshActor* Static = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(),
			FTransform(Pivot) * Piece->MapTransform, Params);
		if (Static == nullptr)
		{
			++NumFailed;
			continue;
		}

		UStaticMeshComponent* SMC = Static->GetStaticMeshComponent();
		SMC->SetMobility(EComponentMobility::Static);
		SMC->SetStaticMesh(Mesh);
		SMC->SetCollisionProfileName(Cat.bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);

		/* Same name, tags and group as the piece it replaces. */
		Static->SetActorLabel(Piece->GetActorLabel());
		Static->Tags = Piece->Tags;
		if (AActor* Group = Piece->GetAttachParentActor())
		{
			Static->AttachToActor(Group, FAttachmentTransformRules::KeepWorldTransform);
		}
		World->EditorDestroyActor(Piece, /*bShouldModifyLevel*/ true);
		++NumBaked;
	}

	FinalizeMarkings(NumBaked, NumFailed);

	UE_LOG(LogRoadNet, Log, TEXT("[%s] Finalized %d piece(s)/marking(s) into %s (%d failed). Save All to keep the new assets."),
		*GetName(), NumBaked, *ProjectFolder(), NumFailed);
#else
	UE_LOG(LogRoadNet, Warning, TEXT("[%s] FinalizeToStaticMesh is editor-only."), *GetName());
#endif
}

#if WITH_EDITOR

UMaterialInterface* ARoadNetSurfaceImporter::GetOrCreateLabelMaterial(const FString& Folder, FName Label)
{
	return GetOrCreateColorMaterial(Folder, SanitizeName(TEXT("MI_") + Label.ToString()), LabelColor(Label));
}

UMaterialInterface* ARoadNetSurfaceImporter::GetOrCreateColorMaterial(const FString& Folder, const FString& AssetName, const FColor& Color)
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

UStaticMesh* ARoadNetSurfaceImporter::BakeMeshAsset(const FString& Folder, const FString& AssetName,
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
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Bake: could not create package %s."), *GetName(), *PackageName);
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

	/* Ground pieces collide against the exact triangles. */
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

int32 ARoadNetSurfaceImporter::CreateMarkings(AActor* RootActor)
{
	UWorld* World = GetWorld();
	if (World == nullptr || RootActor == nullptr || Data.Markings.Num() == 0) return 0;

	const FName ProjTag = ProjectTag();
	const FString MaterialFolder = ProjectFolder() / TEXT("Materials");
	AActor* MarkingGroup = nullptr;
	TMap<FName, AActor*> KindActors;
	int32 NumCreated = 0;

	TArray<FRoadNetMarkingShape> Shapes;
	RoadNetMarkingBuilder::MakeShapes(Data.Markings, CrosswalkDefaults, GridDefaults, Shapes);

	for (int32 Index = 0; Index < Shapes.Num(); ++Index)
	{
		FRoadNetMarkingShape& Shape = Shapes[Index];
		if (Shape.Id.IsEmpty()) Shape.Id = FString::Printf(TEXT("M%d"), Index);

		if (MarkingGroup == nullptr)
		{
			MarkingGroup = SpawnGroupActor(RootActor, MarkingTag.ToString(), { RoadNetTag, ProjTag, MarkingTag });
		}
		AActor*& KindActor = KindActors.FindOrAdd(Shape.Kind);
		if (KindActor == nullptr)
		{
			KindActor = SpawnGroupActor(MarkingGroup, Shape.Kind.ToString(), { RoadNetTag, ProjTag, MarkingTag, Shape.Kind });
		}

		const FColor Paint = MarkingColor(Shape.Color);
		UMaterialInterface* PaintMaterial = GetOrCreateColorMaterial(MaterialFolder, SanitizeName(TEXT("MI_Marking_") + Shape.Color.ToString()), Paint);
		UMaterialInterface* BaseMaterial = nullptr;
		if (Shape.Shape == ERoadNetMarkingShape::Crosswalk)
		{
			BaseMaterial = CrosswalkBaseMaterial.IsNull() ? nullptr : CrosswalkBaseMaterial.LoadSynchronous();
			if (BaseMaterial == nullptr) BaseMaterial = GetOrCreateColorMaterial(MaterialFolder, CrosswalkBaseMaterialName, CrosswalkBaseColor);
		}

		/* Actor origin at the marking's pivot (map space → world through this importer's transform). */
		const FVector Pivot = RoadNetMarkingBuilder::ComputePivot(Shape.Points);
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		ARoadNetMarking* Actor = World->SpawnActor<ARoadNetMarking>(ARoadNetMarking::StaticClass(), FTransform(Pivot) * GetActorTransform(), Params);
		if (Actor == nullptr) continue;

		Actor->InitFromShape(Data.Project, Shape, MarkingHeight, Paint, CrosswalkBaseColor, PaintMaterial, BaseMaterial, GetActorTransform());

		/* Tags: the seg class (LaneLineDashed, Crosswalk, ...) is what CloneSegCapture matches. */
		Actor->SetActorLabel(FString::Printf(TEXT("%s_%s"), *Shape.Kind.ToString(), *Shape.Id));
		Actor->Tags = { RoadNetTag, ProjTag, MarkingTag };
		Actor->Tags.AddUnique(Shape.Kind);
		Actor->Tags.AddUnique(FName(*Shape.Id));
		const FName Seg = RoadNetMarkingBuilder::SegClassForKind(Shape.Kind);
		if (!Seg.IsNone()) Actor->Tags.AddUnique(Seg);
		Actor->AttachToActor(KindActor, FAttachmentTransformRules::KeepWorldTransform);
		++NumCreated;
	}
	return NumCreated;
}

void ARoadNetSurfaceImporter::FinalizeMarkings(int32& NumBaked, int32& NumFailed)
{
	UWorld* World = GetWorld();
	if (World == nullptr) return;

	const FString MaterialFolder = ProjectFolder() / TEXT("Materials");
	for (ARoadNetMarking* Marking : GatherMarkings())
	{
		FRoadNetMarkingShape Shape;
		Marking->GetMapShape(Shape);
		const FVector Pivot = RoadNetMarkingBuilder::ComputePivot(Shape.Points);

		FRoadNetMeshData Paint;
		FRoadNetMeshData Base;
		if (!RoadNetMarkingBuilder::BuildShape(Shape, Marking->Height, Marking->PaintColor, Marking->BaseColor, Paint, Base))
		{
			UE_LOG(LogRoadNet, Warning, TEXT("[%s] Finalize: marking '%s' produced no geometry — kept as is."), *GetName(), *Shape.Id);
			++NumFailed;
			continue;
		}
		for (FVector& V : Paint.Verts) V -= Pivot;
		for (FVector& V : Base.Verts) V -= Pivot;

		UMaterialInterface* PaintMaterial = Marking->PaintMaterial ? Marking->PaintMaterial.Get()
			: GetOrCreateColorMaterial(MaterialFolder, SanitizeName(TEXT("MI_Marking_") + Shape.Color.ToString()), Marking->PaintColor);
		UMaterialInterface* BaseMaterial = Marking->BaseMaterial ? Marking->BaseMaterial.Get()
			: (Base.IsEmpty() ? nullptr : GetOrCreateColorMaterial(MaterialFolder, CrosswalkBaseMaterialName, Marking->BaseColor));

		UStaticMesh* Mesh = BakeMeshAsset(ProjectFolder() / MarkingTag.ToString() / SanitizeName(Shape.Kind.ToString()), MarkingAssetName(Shape.Kind, Shape.Id),
			{ &Paint, &Base }, { PaintMaterial, BaseMaterial }, /*bCollision*/ false);
		if (Mesh == nullptr)
		{
			++NumFailed;
			continue;
		}

		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		AStaticMeshActor* Static = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(Pivot) * Marking->MapTransform, Params);
		if (Static == nullptr)
		{
			++NumFailed;
			continue;
		}

		UStaticMeshComponent* SMC = Static->GetStaticMeshComponent();
		SMC->SetMobility(EComponentMobility::Static);
		SMC->SetStaticMesh(Mesh);
		SMC->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		SMC->SetCastShadow(false);

		Static->SetActorLabel(Marking->GetActorLabel());
		Static->Tags = Marking->Tags;
		if (AActor* Group = Marking->GetAttachParentActor())
		{
			Static->AttachToActor(Group, FAttachmentTransformRules::KeepWorldTransform);
		}
		World->EditorDestroyActor(Marking, /*bShouldModifyLevel*/ true);
		++NumBaked;
	}
}

AActor* ARoadNetSurfaceImporter::SpawnGroupActor(AActor* Parent, const FString& Label, const TArray<FName>& GroupTags)
{
	UWorld* World = GetWorld();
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
	Group->SetActorTransform(Parent ? Parent->GetActorTransform() : GetActorTransform());

	Group->SetActorLabel(Label);
	Group->Tags = GroupTags;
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
