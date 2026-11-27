// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialInterface.h"
#include "RoadNetSurfaceTypes.generated.h"

/** One label declared in the RoadNet Studio export (labels[]): name, kind and the annotation colour. */
USTRUCT(BlueprintType)
struct FRoadNetSurfaceLabel
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Name;

	/** "reference" (lane surfaces) or "region" (areas). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Kind;

	/** Annotation colour from the export (sRGB). Used as the placeholder material colour. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FColor Color = FColor::White;
};

/** One closed surface polygon (a reference[] or regions[] entry). Points are UE cm in map space. */
USTRUCT(BlueprintType)
struct FRoadNetSurfacePolygon
{
	GENERATED_BODY()

	/** RoadNet id, e.g. "R29". Used for asset / actor names. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Id;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Label;

	/** Outline in map space (cm, X east / Y south / Z up), open loop (last point != first). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FVector> Points;

	/** RoadNet point id per point (same index as Points). Neighbouring polygons share ids on common vertices;
	    None = a point added in UE that has not been exported yet. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FName> PointIds;
};

/**
 * One painted shape of a marking (markings[].boxes[]). Points (map space, cm) form a ribbon outline: the first half
 * runs along one side, the second half comes back along the other, so point i faces point N-1-i. A plain box is 4
 * points (P0 (0,0) → P1 (U,0) → P2 (U,V) → P3 (0,V)). UVs are metres: U along the line, V across it.
 */
USTRUCT(BlueprintType)
struct FRoadNetMarkingBox
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FVector> Points;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FVector2D> UVs;
};

/** One road marking (markings[] entry): lane lines, stop lines, crosswalks, cross-hatch areas... */
USTRUCT(BlueprintType)
struct FRoadNetMarkingData
{
	GENERATED_BODY()

	/** RoadNet id, e.g. "M4". */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Id;

	/** white_dash, lane, white_solid, double_yellow, double_white, edge, moto_line, stop, crosswalk, grid, parking_car, ... */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Kind;

	/** Paint colour name (key into the marking file's colors): white, yellow, red. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Color;

	/** Road id the marking was generated for (empty for hand-drawn markings). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Road;

	/** Generated automatically by RoadNet Studio (false = drawn by hand). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	bool bAuto = false;

	/** Area marking (crosswalk / grid): the box is the outline, the pattern inside is generated in UE. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	bool bArea = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float WidthCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FRoadNetMarkingBox> Boxes;
};

/**
 * Crosswalk (斑馬線) pattern: a coloured base (the editable outline) with white stripes running parallel to traffic.
 * The stripes are not dragged — they are laid out from these numbers, centred on the base and clipped to it.
 */
USTRUCT(BlueprintType)
struct FRoadNetCrosswalkSetting
{
	GENERATED_BODY()

	/** Number of stripes. 0 = fit as many as the base holds (Auto Fit Stripes writes the fitted number here).
	    Stripes that fall outside the base are dropped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0"))
	int32 StripeCount = 0;

	/** Stripe width (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "1.0"))
	float StripeWidth = 40.0f;

	/** Gap between stripes (cm). Taiwan: 40 - 80. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0.0"))
	float StripeGap = 60.0f;

	/** Base left uncovered at both ends of each stripe (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0.0"))
	float SideMargin = 40.0f;

	/** Paint the coloured (green) base under the stripes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bBase = true;

	/** Stripes repeat along the box's longer side (= across the road). Flip turns the pattern 90°. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bFlipStripes = false;
};

/** Line marking pattern, painted along the editable centre line. */
USTRUCT(BlueprintType)
struct FRoadNetLineSetting
{
	GENERATED_BODY()

	/** Paint width of each line (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "1.0"))
	float Width = 10.0f;

	/** Parallel lines (2 = double yellow). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "1", ClampMax = "4"))
	int32 LineCount = 1;

	/** Centre-to-centre distance of parallel lines (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0.0", EditCondition = "LineCount > 1"))
	float LineSpacing = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bDashed = false;

	/** Dash length (cm). Dashes start at the first centre-line point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "1.0", EditCondition = "bDashed"))
	float DashLength = 450.0f;

	/** Gap between dashes (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "1.0", EditCondition = "bDashed"))
	float DashGap = 650.0f;
};

UENUM(BlueprintType)
enum class ERoadNetMarkingShape : uint8
{
	/** Centre line + line pattern (lane lines, stop lines, double yellow). */
	Line,
	/** Outline = crosswalk base, stripes generated. */
	Crosswalk,
	/** Outline = cross-hatch frame, diagonals generated. */
	Grid,
	/** Outline filled with paint (anything else). */
	Fill,
	/** Outline painted as a closed line (parking spaces). */
	Outline,
};

/** Cross-hatch (網狀線) pattern: a frame plus two sets of 45° lines, clipped to the box. */
USTRUCT(BlueprintType)
struct FRoadNetGridSetting
{
	GENERATED_BODY()

	/** Line width of the frame and the diagonals (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "1.0"))
	float LineWidth = 15.0f;

	/** Distance between parallel diagonals (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "10.0"))
	float Spacing = 150.0f;
};

/**
 * Editable form of a marking: what a RoadNetMarking actor holds. Built from the export's boxes (dash segments are
 * chained into one dashed line, ribbons become centre lines) and turned back into boxes by Export Json.
 */
USTRUCT(BlueprintType)
struct FRoadNetMarkingShape
{
	GENERATED_BODY()

	/** RoadNet id written back on export (the first of SourceIds). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Id;

	/** Every markings[] entry this shape was made from (several for a chained dashed line). Export keeps Id and
	    removes the others. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FString> SourceIds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Kind;

	/** Paint colour name (white / yellow / red). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName Color;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	ERoadNetMarkingShape Shape = ERoadNetMarkingShape::Line;

	/** Map space (cm): the centre line (Line) or the outline (others). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FVector> Points;

	/** Pattern direction in map space: crosswalk stripes repeat along it, grid diagonals are 45° to it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FVector2D Axis = FVector2D(1.0, 0.0);

	/** Marking-layer z written back to the json (the export's z, not the UE paint height). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float JsonZ = 5.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FRoadNetLineSetting Line;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FRoadNetCrosswalkSetting Crosswalk;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FRoadNetGridSetting Grid;
};

/** Everything read from the base (*.base.ue5.json) and marking (*.marking.ue5.json) layers. */
USTRUCT(BlueprintType)
struct FRoadNetSurfaceData
{
	GENERATED_BODY()

	/** "project" field — names the output folder (/Game/RoadNet/<Project>). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString Project;

	/** Absolute path of the base file (Export Json writes the polygons back to it). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString SourceFile;

	/** Absolute path of the marking file (Export Json writes the markings back to it). Empty = no markings loaded. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FString MarkingSourceFile;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FRoadNetSurfaceLabel> Labels;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FRoadNetSurfacePolygon> Polygons;

	/** colors: paint colour name → colour (sRGB). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TMap<FName, FColor> MarkingColors;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	TArray<FRoadNetMarkingData> Markings;

	const FRoadNetSurfaceLabel* FindLabel(FName Name) const
	{
		return Labels.FindByPredicate([Name](const FRoadNetSurfaceLabel& L) { return L.Name == Name; });
	}
};

/**
 * How one output category is built. Labels map to exactly one category; every polygon of those labels becomes
 * its own StaticMesh + actor, grouped under the category in the Outliner and Content Browser.
 */
USTRUCT(BlueprintType)
struct FRoadNetCategorySetting
{
	GENERATED_BODY()

	/** Category name — folder name and Outliner group, e.g. "Road", "Pavement". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	FName Category;

	/** RoadNet labels that belong to this category. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	TArray<FName> Labels;

	/**
	 * Segmentation class (CloneSegManager). Written into the StaticMesh name (SegManager matches mesh names) and
	 * added as an actor tag. None = no class (e.g. House footprints are only placement references).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	FName SegClass;

	/** Material for every piece of this category. Empty = a per-label colour instance (MI_<Label>) is generated.
	    UVs are map-space metres (continuous across pieces) — control texture density with a tiling parameter in
	    the material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** Top surface height (cm) above the map plane. Small values lift the face to avoid z-fighting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet", meta = (ClampMin = "0.0"))
	float Height = 0.0f;

	/** Close the sides from the ground up to Height (curb walls). Off = the face just floats at Height. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bWalls = false;

	/** Give the baked actors collision (complex-as-simple). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bCollision = true;

	/** Skip this category in preview and bake. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bEnabled = true;
};
