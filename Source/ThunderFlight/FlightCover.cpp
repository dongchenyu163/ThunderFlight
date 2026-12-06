#include "FlightCover.h"

FFlightPillar FlightCover::Classic(int32 Index)
{
	return Index == 0 ? FFlightPillar{{-35, -315}, 82, 76} : FFlightPillar{{95, 330}, 99, 98};
}

FFlightPillar FlightCover::Airspace(int32 Index, FVector NodeOrigin, FVector2D Heading)
{
	const FVector2D Right(-Heading.Y, Heading.X);
	const FVector2D Offset = Index == 0 ? Heading * 1450. - Right * 470. : Heading * 2450. + Right * 660.;
	return {FVector2D(NodeOrigin) + Offset, Index == 0 ? 245.f : 318.f,
		FMath::Clamp(float(NodeOrigin.Z) + (Index == 0 ? 210.f : 440.f), 730.f, 6200.f)};
}

double FlightCover::Entry(FVector Start, FVector End, const FFlightPillar& Pillar)
{
	const FVector Delta = End - Start;
	const FVector2D Ray(Delta), Offset = FVector2D(Start) - Pillar.Center;
	double Enter = 0., Leave = 1.;
	const double C = Offset.SizeSquared() - FMath::Square(Pillar.Radius);
	const double A = Ray.SizeSquared();
	if (A < UE_SMALL_NUMBER)
	{
		if (C > 0.) return 2.;
	}
	else
	{
		const double B = FVector2D::DotProduct(Offset, Ray);
		const double D = B * B - A * C;
		if (D < 0.) return 2.;
		const double Root = FMath::Sqrt(D);
		const double InvLengthSq = 1. / FMath::Max(A, double(UE_SMALL_NUMBER));
		Enter = FMath::Max(Enter, (-B - Root) * InvLengthSq);
		Leave = FMath::Min(Leave, (-B + Root) * InvLengthSq);
	}
	if (FMath::Abs(Delta.Z) < UE_SMALL_NUMBER)
	{
		if (Start.Z > Pillar.Top) return 2.;
	}
	else
	{
		const double Roof = (Pillar.Top - Start.Z) * FMath::Sign(Delta.Z) / FMath::Max(FMath::Abs(Delta.Z), double(UE_SMALL_NUMBER));
		if (Delta.Z > 0.) Leave = FMath::Min(Leave, Roof);
		else Enter = FMath::Max(Enter, Roof);
	}
	return Enter <= Leave ? Enter : 2.;
}

double FlightCover::ClassicEntry(FVector2D Start, FVector2D End)
{
	double First = 2.;
	for (int32 I = 0; I < Count; ++I)
		First = FMath::Min(First, Entry(FVector(Start, 0), FVector(End, 0), Classic(I)));
	return First;
}

FVector2D FlightCover::Outside(FVector2D Position, const FFlightPillar& Pillar, float Clearance)
{
	const FVector2D Offset = Position - Pillar.Center;
	const double Radius = Pillar.Radius + Clearance;
	if (Offset.SizeSquared() >= Radius * Radius) return Position;
	return Pillar.Center + (Offset.IsNearlyZero() ? FVector2D(-1, 0) : Offset.GetSafeNormal()) * Radius;
}

void FlightCover::Mesh(const FFlightPillar& Pillar, float BaseZ,
	TFunctionRef<void(FVector, FVector, FVector, FColor)> Face)
{
	const FColor Rock[] = {{77, 99, 106}, {92, 113, 113}, {111, 129, 121}, {98, 114, 114}};
	const FColor Cap[] = {{141, 166, 130}, {151, 173, 137}, {126, 152, 120}};
	const FVector Center(Pillar.Center, Pillar.Top);
	constexpr int32 Sides = 12;
	for (int32 I = 0; I < Sides; ++I)
	{
		const FVector2D A = FVector2D(1, 0).GetRotated(I * 30.);
		const FVector2D B = FVector2D(1, 0).GetRotated((I + 1) * 30.);
		const FVector FloorA(Pillar.Center + A * Pillar.Radius, BaseZ), FloorB(Pillar.Center + B * Pillar.Radius, BaseZ);
		const FVector RoofA(Pillar.Center + A * Pillar.Radius * .94, Pillar.Top), RoofB(Pillar.Center + B * Pillar.Radius * .94, Pillar.Top);
		Face(FloorA, RoofA, RoofB, Rock[I % 4]);
		Face(FloorA, RoofB, FloorB, Rock[(I + 1) % 4]);
		Face(Center, RoofB, RoofA, Cap[I % 3]);
	}
}
