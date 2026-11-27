// Copyright KopherBit. All Rights Reserved.

#include "RoadNetSurfaceMeshBuilder.h"
#include "CompGeom/Delaunay2.h"
#include "Curve/GeneralPolygon2.h"
#include "Polygon2.h"
#include "Algo/Reverse.h"

namespace
{
	/* Points closer than this (cm) are merged — duplicate / closing points break the triangulation. */
	constexpr double WeldDistance = 0.1;

	/* Append one triangle facing DesiredNormal. UE is left-handed: a face visible from the DesiredNormal side has
	   its right-hand cross product pointing AWAY, so swap B/C when it points toward DesiredNormal. */
	void AddTri(FRoadNetMeshData& Out, int32 A, int32 B, int32 C, const FVector& DesiredNormal)
	{
		const FVector Cross = FVector::CrossProduct(Out.Verts[B] - Out.Verts[A], Out.Verts[C] - Out.Verts[A]);
		if (FVector::DotProduct(Cross, DesiredNormal) > 0.0) Swap(B, C);
		Out.Tris.Add(A); Out.Tris.Add(B); Out.Tris.Add(C);
	}

	int32 AddVert(FRoadNetMeshData& Out, const FVector& P, const FVector& N, const FVector2D& UV, const FColor& Color,
		const FVector& TangentX)
	{
		Out.Verts.Add(P);
		Out.Normals.Add(N);
		Out.UVs.Add(UV);
		Out.Colors.Add(Color);
		Out.Tangents.Add(FProcMeshTangent(TangentX, false));
		return Out.Verts.Num() - 1;
	}
}

FVector RoadNetSurfaceMeshBuilder::ComputePivot(const TArray<FVector>& Outline)
{
	FBox2D Box(ForceInit);
	for (const FVector& P : Outline) Box += FVector2D(P.X, P.Y);
	const FVector2D C = Box.GetCenter();
	return FVector(C.X, C.Y, 0.0);
}

void RoadNetSurfaceMeshBuilder::Append(FRoadNetMeshData& A, const FRoadNetMeshData& B)
{
	const int32 Offset = A.Verts.Num();
	A.Verts.Append(B.Verts);
	A.Normals.Append(B.Normals);
	A.UVs.Append(B.UVs);
	A.Colors.Append(B.Colors);
	A.Tangents.Append(B.Tangents);
	for (const int32 T : B.Tris) A.Tris.Add(T + Offset);
}

bool RoadNetSurfaceMeshBuilder::BuildPolygon(const TArray<FVector>& Outline, float TopZ, bool bWalls, const FVector& Pivot,
	const FColor& Color, FRoadNetMeshData& Out)
{
	return BuildPrism(Outline, 0.0f, TopZ, Pivot, Color, Out, bWalls ? &Out : nullptr);
}

bool RoadNetSurfaceMeshBuilder::BuildPrism(const TArray<FVector>& Outline, float BaseZ, float TopZ, const FVector& Pivot,
	const FColor& Color, FRoadNetMeshData& OutTop, FRoadNetMeshData* OutWalls)
{
	using namespace UE::Geometry;

	/* Clean outline: drop consecutive duplicates and an explicit closing point. */
	TArray<FVector2d> Poly;
	for (const FVector& P : Outline)
	{
		const FVector2d V(P.X, P.Y);
		if (Poly.Num() == 0 || FVector2d::Distance(Poly.Last(), V) > WeldDistance) Poly.Add(V);
	}
	while (Poly.Num() > 1 && FVector2d::Distance(Poly[0], Poly.Last()) <= WeldDistance) Poly.Pop();
	if (Poly.Num() < 3) return false;

	/* RoadNet outlines come in either winding — normalise to CCW (positive area) for the triangulator. */
	double Area2 = 0.0;
	for (int32 i = 0; i < Poly.Num(); ++i)
	{
		const FVector2d& A = Poly[i];
		const FVector2d& B = Poly[(i + 1) % Poly.Num()];
		Area2 += A.X * B.Y - B.X * A.Y;
	}
	if (Area2 < 0.0) Algo::Reverse(Poly);

	FPolygon2d OuterPoly;
	for (const FVector2d& P : Poly) OuterPoly.AppendVertex(P);
	const FGeneralPolygon2d GenPoly(OuterPoly);

	FDelaunay2 Delaunay;
	TArray<FIndex3i> Tris2;
	TArray<FVector2d> DVerts;
	if (!Delaunay.Triangulate(GenPoly, &Tris2, &DVerts, /*bFallbackToGeneralizedWinding*/ true) || Tris2.Num() == 0)
	{
		return false;
	}

	/* TOP face — shared vertices, normal up, map-space metre UVs. */
	const FVector Up = FVector::UpVector;
	const int32 TopBase = OutTop.Verts.Num();
	for (const FVector2d& V : DVerts)
	{
		AddVert(OutTop, FVector(V.X, V.Y, TopZ) - Pivot, Up, FVector2D(V.X / 100.0, V.Y / 100.0), Color, FVector::ForwardVector);
	}
	for (const FIndex3i& T : Tris2)
	{
		AddTri(OutTop, TopBase + T.A, TopBase + T.B, TopBase + T.C, Up);
	}

	/* WALLS — one quad per outline edge from BaseZ up to TopZ (CCW outline → right side is outward). */
	if (OutWalls != nullptr && TopZ - BaseZ > KINDA_SMALL_NUMBER)
	{
		FRoadNetMeshData& W = *OutWalls;
		double DistAcc = 0.0;
		const int32 N = Poly.Num();
		const double VTop = (TopZ - BaseZ) / 100.0;
		for (int32 i = 0; i < N; ++i)
		{
			const FVector2d& A = Poly[i];
			const FVector2d& B = Poly[(i + 1) % N];
			const FVector2d Dir = (B - A).GetSafeNormal();
			const FVector Outward(Dir.Y, -Dir.X, 0.0);
			const FVector Along(Dir.X, Dir.Y, 0.0);
			const double SegLen = FVector2d::Distance(A, B);
			const double U0 = DistAcc / 100.0;
			const double U1 = (DistAcc + SegLen) / 100.0;

			const int32 B0 = AddVert(W, FVector(A.X, A.Y, BaseZ) - Pivot, Outward, FVector2D(U0, 0.0), Color, Along);
			const int32 B1 = AddVert(W, FVector(B.X, B.Y, BaseZ) - Pivot, Outward, FVector2D(U1, 0.0), Color, Along);
			const int32 T1 = AddVert(W, FVector(B.X, B.Y, TopZ) - Pivot, Outward, FVector2D(U1, VTop), Color, Along);
			const int32 T0 = AddVert(W, FVector(A.X, A.Y, TopZ) - Pivot, Outward, FVector2D(U0, VTop), Color, Along);
			AddTri(W, B0, B1, T1, Outward);
			AddTri(W, B0, T1, T0, Outward);
			DistAcc += SegLen;
		}
	}
	return true;
}
