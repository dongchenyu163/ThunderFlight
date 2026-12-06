#include "FlightCoast.h"

#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"

namespace
{
constexpr float SeaLevel = -190.f;
constexpr float StripLength = 1800.f;
constexpr float HalfWidth = 1500.f;

FLinearColor Pigment(uint8 R, uint8 G, uint8 B)
{
	return FLinearColor(FColor(R, G, B));
}

struct FCoastalMesh
{
	TArray<FVector> Points;
	TArray<int32> Indices;
	TArray<FLinearColor> Colors;

	void Triangle(const FVector& A, const FVector& B, const FVector& C, FLinearColor Color)
	{
		const int32 Start = Points.Num();
		Points.Append({A, B, C});
		// Vertices are ordered counter-clockwise in XY. UE's top-facing winding is reversed.
		Indices.Append({Start, Start + 2, Start + 1});
		Color.A = 1.f;
		Colors.Append({Color, Color, Color});
	}
};

constexpr int32 SeaRows = 9;
constexpr int32 SeaColumns = 12;

FVector SeaPoint(int32 Strip, int32 Row, int32 Column)
{
	const int32 GlobalRow = (Strip * SeaRows + Row) % (3 * SeaRows);
	FRandomStream Random(12839 + 317 * GlobalRow + 1579 * Column);
	const float ShiftX = Row == 0 || Row == SeaRows ? 0.f : Random.FRandRange(-63.f, 63.f);
	const float ShiftY = Column == 0 || Column == SeaColumns ? 0.f : Random.FRandRange(-66.f, 66.f);
	return FVector(StripLength * Row / SeaRows + ShiftX, 2.f * HalfWidth * Column / SeaColumns - HalfWidth + ShiftY, SeaLevel);
}

void AddSea(FCoastalMesh& Mesh, int32 Strip, FRandomStream& Random)
{
	const FLinearColor Deep = Pigment(24, 64, 78);
	const FLinearColor Outer = Pigment(39, 90, 96);
	for (int32 Row = 0; Row < SeaRows; ++Row)
	{
		for (int32 Column = 0; Column < SeaColumns; ++Column)
		{
			const FVector A = SeaPoint(Strip, Row, Column);
			const FVector B = SeaPoint(Strip, Row + 1, Column);
			const FVector C = SeaPoint(Strip, Row + 1, Column + 1);
			const FVector D = SeaPoint(Strip, Row, Column + 1);
			const float Shore = FMath::SmoothStep(310.f, 1300.f, FMath::Abs(static_cast<float>((A.Y + C.Y) * 0.5)));
			const FLinearColor Color = FMath::Lerp(Deep, Outer, Shore);
			const float Contrast = 0.06f + Shore * 0.05f;
			const FLinearColor First = Color * (1.f + Random.FRandRange(-Contrast, Contrast));
			const FLinearColor Second = Color * (1.f + Random.FRandRange(-Contrast, Contrast));
			if ((Row + Column + Strip * SeaRows) % 2 == 0)
			{
				Mesh.Triangle(A, B, C, First);
				Mesh.Triangle(A, C, D, Second);
			}
			else
			{
				Mesh.Triangle(A, B, D, First);
				Mesh.Triangle(B, C, D, Second);
			}
		}
	}

	for (int32 I = 0; I < 170; ++I)
	{
		const float X = Random.FRandRange(75.f, StripLength - 75.f);
		const float Y = Random.FRandRange(-HalfWidth + 24.f, HalfWidth - 24.f);
		const bool bCenter = FMath::Abs(Y) < 430.f;
		const float Length = Random.FRandRange(12.f, bCenter ? 45.f : 69.f);
		const float Width = Random.FRandRange(0.8f, bCenter ? 1.8f : 3.3f);
		const FVector Center(X, Y, SeaLevel + 0.65f);
		const FVector Direction(Length, Length * -0.16f, 0);
		const FVector Normal(0, Width, 0);
		const FLinearColor Crest = bCenter ? Pigment(34, 79, 88) : Pigment(62, 110, 110) * Random.FRandRange(.72f, 1.f);
		Mesh.Triangle(Center - Direction, Center + Direction, Center + Normal, Crest);
		Mesh.Triangle(Center - Direction, Center - Normal, Center + Direction, Crest);
	}
}

void AddSpire(FCoastalMesh& Mesh, FVector Base, float Radius, float Height, float CapRadius, int32 Sides, float Rotation, FLinearColor Color)
{
	for (int32 I = 0; I < Sides; ++I)
	{
		const float Angle = Rotation + 2.f * PI * I / Sides;
		const float NextAngle = Rotation + 2.f * PI * (I + 1) / Sides;
		const FVector Unit(FMath::Cos(Angle), FMath::Sin(Angle), 0);
		const FVector NextUnit(FMath::Cos(NextAngle), FMath::Sin(NextAngle), 0);
		const FVector A = Base + Radius * Unit;
		const FVector B = Base + Radius * NextUnit;
		const FVector Top = Base + FVector(0, 0, Height);
		const FVector C = Top + CapRadius * NextUnit;
		const FVector D = Top + CapRadius * Unit;
		const float Sun = 0.87f + .19f * FMath::Cos(Angle + .7f);
		Mesh.Triangle(A, B, C, Color * Sun);
		if (CapRadius > 0)
		{
			Mesh.Triangle(A, C, D, Color * Sun);
			Mesh.Triangle(Top, D, C, Color * 1.09f);
		}
	}
}

void AddPine(FCoastalMesh& Mesh, FVector Base, float Height, float Rotation)
{
	const FLinearColor Needles = Pigment(48, 89, 78);
	AddSpire(Mesh, Base, Height * .075f, Height * .44f, Height * .053f, 4, Rotation, Pigment(92, 78, 63));
	AddSpire(Mesh, Base + FVector(0,0,Height*.2f), Height*.31f, Height*.61f, 0, 5, Rotation, Needles);
	AddSpire(Mesh, Base + FVector(0,0,Height*.48f), Height*.22f, Height*.52f, 0, 5, Rotation + .25f, Needles * 1.13f);
}

void AddBeacon(FCoastalMesh& Mesh, FVector Base)
{
	const FLinearColor Ivory = Pigment(211, 207, 167);
	const FLinearColor Vermilion = Pigment(178, 88, 77);
	AddSpire(Mesh, Base, 19, 7, 14, 6, .3f, Pigment(120, 120, 106));
	Base.Z += 7;
	AddSpire(Mesh, Base, 8.5f, 15, 7.3f, 6, .3f, Ivory);
	Base.Z += 15;
	AddSpire(Mesh, Base, 7.3f, 10, 6.4f, 6, .3f, Vermilion);
	Base.Z += 10;
	AddSpire(Mesh, Base, 6.4f, 12, 5.6f, 6, .3f, Ivory);
	Base.Z += 12;
	AddSpire(Mesh, Base, 8.5f, 4, 8.5f, 6, .3f, Vermilion);
	Base.Z += 4;
	AddSpire(Mesh, Base, 5.7f, 7, 5.7f, 6, .3f, Pigment(243, 205, 123));
	Base.Z += 7;
	AddSpire(Mesh, Base, 8, 7, 0, 6, .3f, Vermilion);
}

struct FIsland
{
	float X, Y, RadiusX, RadiusY, Height;
	int32 Trees;
	bool bBeacon;
};

void AddIsland(FCoastalMesh& Mesh, const FIsland& Island, FRandomStream& Random)
{
	constexpr int32 Corners = 13;
	const float AngleOffset = Random.FRandRange(-.2f, .2f);
	FVector2D Shape[Corners];
	for (int32 I = 0; I < Corners; ++I)
	{
		const float Angle = AngleOffset + (I * 2 * PI / Corners) + Random.FRandRange(-.085f, .085f);
		const float Radial = Random.FRandRange(.78f, 1.08f);
		Shape[I] = FVector2D(Island.RadiusX * Radial * FMath::Cos(Angle), Island.RadiusY * Radial * FMath::Sin(Angle));
	}
	const FVector Center(Island.X, Island.Y, SeaLevel);
	const FVector RidgeOffset(Island.RadiusX * Random.FRandRange(-.12f,.12f), Island.RadiusY * Random.FRandRange(-.1f,.1f), 0);
	const float Scale[] = { 1, .87f, .74f, .66f, .57f, .38f, .22f };
	const float Elevation[] = { 1, 1.6f, 2.5f, 4, Island.Height * .26f, Island.Height * .76f, Island.Height };
	const FLinearColor Layers[] = {
		Pigment(41, 104, 103), Pigment(56, 129, 124), Pigment(83, 150, 139),
		Pigment(161, 173, 143), Pigment(191, 172, 132), Pigment(125, 128, 108), Pigment(107, 131, 106)
	};
	FVector Previous[Corners];
	for (int32 Layer = 0; Layer < UE_ARRAY_COUNT(Scale); ++Layer)
	{
		FVector Ring[Corners];
		for (int32 I = 0; I < Corners; ++I)
		{
			const float Roughness = Layer >= 4 && Layer <= 5 ? Random.FRandRange(.89f, 1.11f) : 1.f;
			Ring[I] = Center + FVector(Shape[I] * Scale[Layer], Elevation[Layer] * Roughness) + RidgeOffset * (1.f - Scale[Layer]);
		}
		if (Layer > 0)
		{
			for (int32 I = 0; I < Corners; ++I)
			{
				const int32 Next = (I + 1) % Corners;
				const float Sun = Layer >= 4 ? .93f + .17f * FMath::Cos(AngleOffset + 2.f * PI * I / Corners + .7f) : 1.f;
				const FLinearColor Color = Layers[Layer - 1] * Sun;
				Mesh.Triangle(Previous[I], Previous[Next], Ring[Next], Color * Random.FRandRange(.96f, 1.035f));
				Mesh.Triangle(Previous[I], Ring[Next], Ring[I], Color);
			}
		}
		FMemory::Memcpy(Previous, Ring, sizeof(Ring));
	}
	const FVector Summit = Center + FVector(0,0,Island.Height) + RidgeOffset*.78f;
	for (int32 I = 0; I < Corners; ++I)
	{
		Mesh.Triangle(Summit, Previous[I], Previous[(I+1) % Corners], Layers[6] * Random.FRandRange(.98f,1.035f));
	}
	if (Island.bBeacon)
	{
		AddBeacon(Mesh, Summit);
	}
	for (int32 I = 0; I < Island.Trees; ++I)
	{
		// All tree roots sit on the flat summit, including wide, squat islets.
		const float Angle = Random.FRandRange(0.f, 2.f * PI);
		const float Radius = FMath::Sqrt(Random.FRand()) * .145f;
		const FVector Tree = Summit + FVector(Island.RadiusX * Radius * FMath::Cos(Angle), Island.RadiusY * Radius * FMath::Sin(Angle), -.5f);
		if (!Island.bBeacon || FVector::DistSquaredXY(Tree, Summit) > 20.f * 20.f)
		{
			AddPine(Mesh, Tree, Random.FRandRange(16.f, 43.f), Angle);
		}
	}
}
}

void FlightCoast::BuildStrip(UProceduralMeshComponent& Mesh, int32 Index, int32 Sector)
{
	const int32 Strip = (Index + Sector + 2) % 3;
	FRandomStream Random(91537 + Strip * 7213);
	FCoastalMesh Coast;
	AddSea(Coast, Strip, Random);
	static constexpr FIsland Islands[][5] = {
		{{450,-845,355,320,64,16,true}, {1220,-1150,390,270,84,20,false}, {1050,-610,95,75,21,0,false}, {850,970,440,325,78,25,false}, {1460,676,146,119,40,4,false}},
		{{610,-1090,410,303,76,18,false}, {1380,-769,270,240,56,10,false}, {855,685,128,104,42,4,false}, {402,939,325,305,76,16,false}, {1340,1100,365,230,68,14,true}},
		{{535,-682,224,177,49,8,false}, {1080,-1050,415,322,86,24,false}, {1378,736,230,191,48,9,false}, {705,1115,454,275,74,18,false}, {327,668,128,91,31,2,false}}
	};
	for (const FIsland& Island : Islands[Strip])
	{
		AddIsland(Coast, Island, Random);
	}
	for (int32 I = 0; Sector > 1 && I < Coast.Points.Num(); ++I)
	{
		auto& P = Coast.Points[I];
		auto& Color = Coast.Colors[I];
		const bool bSea = P.Z < SeaLevel + 3;
		if (Sector % 2 == 0) P.Y = -P.Y;
		if (Sector == 2) Color *= bSea ? FLinearColor(.74f, 1.08f, .89f) : FLinearColor(1.39f, .74f, .57f);
		else if (Sector == 3) Color *= bSea ? FLinearColor(.94f, .82f, 1.25f) : FLinearColor(.77f, 1.04f, 1.12f);
		else Color *= bSea ? FLinearColor(1.12f, .55f, 1.04f) : FLinearColor(1.17f, .67f, .96f);
	}
	Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh.SetGenerateOverlapEvents(false);
	Mesh.SetCanEverAffectNavigation(false);
	Mesh.SetCastShadow(false);
	Mesh.CreateMeshSection_LinearColor(0, Coast.Points, Coast.Indices, {}, {}, Coast.Colors, {}, false, false);
}
