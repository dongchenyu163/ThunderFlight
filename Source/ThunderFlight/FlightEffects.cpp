#include "FlightEffects.h"
#include "FlightRun.h"
#include "FlightCover.h"
#include "FlightCombat.h"
#include "ProceduralMeshComponent.h"

namespace
{
struct FMarks
{
	TArray<FVector> Verts;
	TArray<int32> Indices;
	TArray<FLinearColor> Colors;

	void Tri(FVector2D A, FVector2D B, FVector2D C, float Z, FColor Color)
	{
		const int32 First = Verts.Num();
		Verts.Append({FVector(A, Z), FVector(B, Z), FVector(C, Z)});
		Indices.Append({First, First + 1, First + 2});
		const FLinearColor Linear(Color);
		Colors.Append({Linear, Linear, Linear});
	}

	void Dart(FVector2D Pos, FVector2D Unit, float Nose, float Tail, float Width, float Z, FColor Color)
	{
		const FVector2D Cross(-Unit.Y * Width, Unit.X * Width);
		Tri(Pos + Nose * Unit, Pos + Cross, Pos - Tail * Unit, Z, Color);
		Tri(Pos + Nose * Unit, Pos - Tail * Unit, Pos - Cross, Z, Color);
	}

	void Ring(FVector2D Center, float Outer, float Inner, float Z, FColor Color)
	{
		for (int32 I = 0; I < 12; ++I)
		{
			const FVector2D A = FVector2D(1, 0).GetRotated(I * 30.);
			const FVector2D B = FVector2D(1, 0).GetRotated((I + 1) * 30.);
			Tri(Center + A * Outer, Center + B * Outer, Center + A * Inner, Z, Color);
			Tri(Center + A * Inner, Center + B * Outer, Center + B * Inner, Z, Color);
		}
	}
};
}

void FlightEffects::Draw(UProceduralMeshComponent& Mesh, const FFlightRun& Run)
{
	FMarks M;
	if (Run.HasIslandCover())
		for (int32 I = 0; I < FlightCover::Count; ++I)
			FlightCover::Mesh(FlightCover::Classic(I), -190.f, [&](FVector A, FVector B, FVector C, FColor Color)
			{
				const int32 First = M.Verts.Num();
				M.Verts.Append({A, B, C});
				M.Indices.Append({First, First + 1, First + 2});
				const FLinearColor Tint(Color);
				M.Colors.Append({Tint, Tint, Tint});
			});
	const FVector2D Forward(1, 0);
	if (Run.HUD.Phase != EThunderHUDPhase::Briefing && Run.HUD.HP > 0)
	{
		for (int32 Side : {-1, 1})
		{
			const FVector2D Exhaust = Run.Player + FVector2D(-56, Side * 26);
			const float Flame = 28 + 8 * FMath::Sin(Run.FlightTime * 34);
			M.Dart(Exhaust, Forward, 3, Flame, 6.f, 1, FColor(28, 186, 227));
			M.Dart(Exhaust, Forward, 2, Flame * .55f, 3.f, 2, FColor(201, 255, 255));
		}
		if (Run.bFocus || Run.Invincible > 0)
		{
			M.Ring(Run.Player, Run.bFocus ? 18.f : 65.f, Run.bFocus ? 14.f : 62.f, 44, FColor(128, 255, 236));
			if (Run.bFocus) M.Dart(Run.Player, Forward, 5, 5, 5, 45, FColor::White);
		}
	}
	for (const auto& Shot : Run.Shots)
	{
		const FVector2D Dir = Shot.Velocity.GetSafeNormal();
		if (Shot.Kind == EFlightShot::Hostile)
		{
			M.Dart(Shot.Pos, Dir, 12, 18, 12, 31, FColor(234, 61, 54));
			M.Dart(Shot.Pos, Dir, 8, 9, 7, 32, FColor(255, 205, 97));
			M.Dart(Shot.Pos, Dir, 4, 4, 3, 33, FColor(255, 250, 210));
			continue;
		}
		static constexpr float Tails[] = {30, 24, 45, 110, 38, 25};
		static constexpr float Widths[] = {5, 6, 7, 5, 8, 13};
		static const FColor Tints[] = {FColor(88,215,253), FColor(93,242,166), FColor(203,145,250),
			FColor(111,191,255), FColor(112,255,226), FColor(250,133,217)};
		const int32 K = static_cast<int32>(Shot.Kind);
		const FColor Tint = Shot.bCritical ? FColor(255, 226, 113) : Tints[K];
		M.Dart(Shot.Pos, Dir, Widths[K] + 8, Tails[K], Widths[K], 26, Tint);
		M.Dart(Shot.Pos, Dir, 9, Tails[K] * .48f, Widths[K] * .45f, 27, FColor(242, 255, 255));
		if (Shot.Kind == EFlightShot::Plasma) M.Ring(Shot.Pos, 16, 13, 26, Tint);
	}
	for (const auto& Fx : Run.Impacts)
	{
		if (Fx.Radius > 0)
		{
			const float Radius = Fx.Radius * (1 - .9f * Fx.Life / .22f);
			M.Ring(Fx.Start, Radius, FMath::Max(0.f, Radius - 5), 36, FColor(248, 158, 228));
			continue;
		}
		const FVector2D Span = Fx.End - Fx.Start;
		const FVector2D Side = FVector2D(-Span.Y, Span.X).GetSafeNormal();
		FVector2D Previous = Fx.Start;
		for (int32 Seg = 1; Seg <= 4; ++Seg)
		{
			const FVector2D Next = Fx.Start + Span * (Seg / 4.) + Side * (Seg == 4 ? 0 : Seg % 2 ? 10 : -10);
			M.Tri(Previous + 3 * Side, Previous - 3 * Side, Next + 2 * Side, 37, FColor(124, 255, 233));
			M.Tri(Next + 2 * Side, Previous - 3 * Side, Next - 2 * Side, 37, FColor(124, 255, 233));
			Previous = Next;
		}
	}
	for (const auto& E : Run.Enemies)
	{
		if (E.bElite) M.Ring(E.Pos, E.Radius() + 8, E.Radius() + 5, -4, FColor(236, 182, 87));
		if (!Run.bSortie) continue;
		const EFlightRole Role = FlightCombat::Role(E.Kind, E.Id);
		const auto Glyph = FlightCombat::Emblem(Role);
		const FVector2D Marker = E.Pos + FVector2D(E.Radius() + 12, 0);
		const bool bWeak = Role == EFlightRole::Flagship && FlightCombat::CoreExposed(E.Age);
		const FColor Color = bWeak ? FColor(96,255,172) : FColor(255,200,125);
		auto Point = [&](FVector2D P) { return Marker + FVector2D(P.Y, P.X)*12.; };
		for (int32 I = 1; I < Glyph.Num(); I += 2)
		{
			const FVector2D A = Point(Glyph[I-1]), B = Point(Glyph[I]);
			const FVector2D N = (B-A).GetSafeNormal();
			const FVector2D Edge(-N.Y*2.2, N.X*2.2);
			M.Tri(A-Edge, B+Edge, A+Edge, 82, Color);
			M.Tri(A-Edge, B-Edge, B+Edge, 82, Color);
		}
		if (Role == EFlightRole::Charger && E.Age >= 1.15f && E.Age < 2.1f)
			for (int32 I = 1; I <= 8; ++I)
				M.Dart(E.Pos-FVector2D(I*88,0), FVector2D(-1,0), 10, 12, 6, 48, FColor(255,155,80));
		if (Role == EFlightRole::Flagship)
		{
			if (bWeak) M.Ring(E.Pos, 29, 24, 70, Color);
			for (int32 I = 0; I < 2; ++I)
				if (Run.TurretHP[I] > 0) M.Ring(E.Pos + FVector2D(0, I ? 64 : -64), 15, 10, 68, FColor(255,137,75));
		}
	}
	for (const auto& Spark : Run.Sparks)
	{
		const float Size = 2 + 5 * Spark.Life / Spark.MaxLife;
		M.Dart(Spark.Pos, Spark.Velocity.GetSafeNormal(), Size, Size * 2.5f, Size * .55f, 35, Spark.bFriendly ? FColor(109, 232, 234) : FColor(255, 189, 103));
	}
	if (M.Indices.IsEmpty()) Mesh.ClearAllMeshSections();
	else Mesh.CreateMeshSection_LinearColor(0, M.Verts, M.Indices, {}, {}, M.Colors, {}, false);
}
