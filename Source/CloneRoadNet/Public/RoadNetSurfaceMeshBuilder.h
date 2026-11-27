// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

/** Buffers for one procedural mesh section (CreateMeshSection layout). */
struct CLONEROADNET_API FRoadNetMeshData
{
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	bool IsEmpty() const { return Tris.Num() == 0; }
};

/** Turns a RoadNet outline into a flat (or curb-extruded) triangulated surface. */
namespace RoadNetSurfaceMeshBuilder
{
	/**
	 * Triangulate a closed outline (map-space cm, any winding, concave OK) into a top face at TopZ, plus side walls
	 * from Z=0 up to TopZ when bWalls. Positions are written relative to Pivot; UVs are map-space metres (XY / 100)
	 * so textures stay continuous across neighbouring pieces. False when the outline cannot be triangulated.
	 */
	CLONEROADNET_API bool BuildPolygon(const TArray<FVector>& Outline, float TopZ, bool bWalls, const FVector& Pivot,
		const FColor& Color, FRoadNetMeshData& Out);

	/**
	 * Extrude a closed outline into a prism from BaseZ to TopZ (LOD1 building): the top face goes to OutTop, the side
	 * walls to OutWalls (may be the same buffer as OutTop; null = no walls). Same cleaning, winding and UV rules as
	 * BuildPolygon; wall UVs run along the outline (U) and up from BaseZ (V), in metres.
	 */
	CLONEROADNET_API bool BuildPrism(const TArray<FVector>& Outline, float BaseZ, float TopZ, const FVector& Pivot,
		const FColor& Color, FRoadNetMeshData& OutTop, FRoadNetMeshData* OutWalls);

	/** Append B to A (same vertex layout). */
	CLONEROADNET_API void Append(FRoadNetMeshData& A, const FRoadNetMeshData& B);

	/** Pivot used for a baked piece: bounds centre in XY, map plane (Z=0) in Z. */
	CLONEROADNET_API FVector ComputePivot(const TArray<FVector>& Outline);
}
