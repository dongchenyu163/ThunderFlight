#include "FlightArt.h"
#include "FlightRun.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include <initializer_list>

namespace
{
using FlightArt::EAirframe;

enum EPaint { Hull, Panel, Belly, Stripe, Tip, Glass, Exhaust, PaintCount };
const FName PaintNames[] = { TEXT("Hull"), TEXT("Panels"), TEXT("Underside"), TEXT("Stripe"), TEXT("Tips"), TEXT("Glazing"), TEXT("Exhaust") };

// sRGB model-sheet colors, converted to linear when the shared materials are built.
const FColor Liveries[][PaintCount] = {
	{ FColor(233,239,225), FColor(142,184,193), FColor(36,62,87), FColor(29,205,221), FColor(255,192,65), FColor(30,95,125), FColor(119,248,250) },
	{ FColor(220,78,80), FColor(166,63,78), FColor(65,37,55), FColor(248,162,111), FColor(255,220,134), FColor(58,65,93), FColor(255,146,62) },
	{ FColor(161,63,76), FColor(196,107,93), FColor(59,44,61), FColor(246,157,89), FColor(250,212,148), FColor(65,81,107), FColor(255,135,49) },
	{ FColor(221,190,171), FColor(152,102,123), FColor(63,48,72), FColor(196,62,83), FColor(255,180,91), FColor(79,68,108), FColor(255,130,57) },
	{ FColor(225,213,141), FColor(77,117,133), FColor(32,64,79), FColor(236,150,45), FColor(249,242,150), FColor(64,105,115), FColor(255,195,74) },
	{ FColor(246,189,85), FColor(116,124,124), FColor(47,68,77), FColor(253,209,115), FColor(249,231,164), FColor(59,91,100), FColor(246,180,65) },
	{ FColor(227,170,66), FColor(169,93,62), FColor(61,49,60), FColor(250,210,94), FColor(255,239,171), FColor(62,91,111), FColor(250,178,61) }
};

// One cross-section perpendicular to the longitudinal axis of a fuselage or pod.
struct FBodySection
{
	float X, RadiusY, RadiusZ, CenterZ;
	EPaint Paint;
};

// One airfoil section measured along a wing or stabilizer.
struct FWingSection
{
	float Span, FrontX, BackX, Rise, Thickness;
	EPaint Paint;
};

class FAirframeMesh
{
public:
	FMeshDescription Mesh;

	FAirframeMesh() : Attributes(Mesh)
	{
		Attributes.Register();
		Attributes.GetVertexInstanceUVs().SetNumChannels(1);
		for (int32 Index = 0; Index < PaintCount; ++Index)
		{
			Groups[Index] = Mesh.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Groups[Index]] = PaintNames[Index];
		}
	}

	void AddBody(float CenterY, std::initializer_list<FBodySection> Sections)
	{
		static const FVector2f Outline[] = {
			{0.56f,1}, {1,0.32f}, {1,-0.38f}, {0.52f,-1},
			{-0.52f,-1}, {-1,-0.38f}, {-1,0.32f}, {-0.56f,1}
		};
		FVector3f Previous[8];
		FVector3f PreviousCenter = FVector3f::ZeroVector;
		for (const FBodySection& Section : Sections)
		{
			const FVector3f Center(Section.X, CenterY, Section.CenterZ);
			FVector3f Ring[8];
			for (int32 I = 0; I < 8; ++I)
			{
				Ring[I] = Center + FVector3f(0, Outline[I].X * Section.RadiusY, Outline[I].Y * Section.RadiusZ);
			}
			const bool bFirst = &Section == Sections.begin();
			if (!bFirst)
			{
				const FVector3f Inside = (Center + PreviousCenter) * 0.5f;
				for (int32 I = 0; I < 8; ++I)
				{
					const int32 Next = (I+1) % 8;
					Quad(Previous[I], Previous[Next], Ring[Next], Ring[I], Inside, I >= 2 && I <= 4 ? Belly : Section.Paint);
				}
			}
			if (bFirst || &Section + 1 == Sections.end())
			{
				const FVector3f Inside = Center + FVector3f(bFirst ? 1 : -1, 0, 0);
				for (int32 I = 0; I < 8; ++I)
				{
					Face(Center, Ring[I], Ring[(I+1) % 8], Inside, Section.Paint);
				}
			}
			FMemory::Memcpy(Previous, Ring, sizeof(Ring));
			PreviousCenter = Center;
		}
	}

	// Mirroring the same foil gives both wings. A fin maps span into height and cants outward.
	void AddFoils(float BaseY, float BaseZ, bool bFin, std::initializer_list<FWingSection> Sections)
	{
		for (int32 Side : {-1, 1})
		{
			FVector3f Previous[4];
			FVector3f PreviousCenter = FVector3f::ZeroVector;
			for (const FWingSection& S : Sections)
			{
				const auto Point = [&](float X, float Depth)
				{
					return bFin
						? FVector3f(X, Side * (BaseY + S.Span * 0.38f + Depth), BaseZ + S.Span)
						: FVector3f(X, Side * (BaseY + S.Span), BaseZ + S.Rise + Depth);
				};
				const float RidgeX = FMath::Lerp(S.FrontX, S.BackX, 0.35f);
				FVector3f Ring[] = { Point(S.FrontX,0), Point(RidgeX,S.Thickness), Point(S.BackX,0), Point(RidgeX,-S.Thickness) };
				const FVector3f Center = Point(RidgeX,0);
				if (&S != Sections.begin())
				{
					const FVector3f Inside = (Center + PreviousCenter) * 0.5f;
					for (int32 I = 0; I < 4; ++I)
					{
						const int32 Next = (I+1) % 4;
						Quad(Previous[I], Previous[Next], Ring[Next], Ring[I], Inside, I >= 2 && !bFin ? Belly : S.Paint);
					}
				}
				if (&S == Sections.begin() || &S + 1 == Sections.end())
				{
					const float Direction = &S == Sections.begin() ? 1.f : -1.f;
					const FVector3f Inside = Center + (bFin ? FVector3f(0, 0, Direction) : FVector3f(0, Side * Direction, 0));
					Quad(Ring[0], Ring[1], Ring[2], Ring[3], Inside, S.Paint);
				}
				FMemory::Memcpy(Previous, Ring, sizeof(Ring));
				PreviousCenter = Center;
			}
		}
	}

private:
	FStaticMeshAttributes Attributes;
	FPolygonGroupID Groups[PaintCount];

	void Face(FVector3f A, FVector3f B, FVector3f C, const FVector3f& Inside, EPaint Paint)
	{
		FVector3f Normal = FVector3f::CrossProduct(C - A, B - A).GetSafeNormal();
		if (FVector3f::DotProduct(Normal, A - Inside) < 0)
		{
			Swap(B, C);
			Normal = -Normal;
		}
		const FVector3f Tangent = (B - A).GetSafeNormal();
		const FVector3f Corners[] = { A, B, C };
		FVertexInstanceID Triangle[3];
		for (int32 I = 0; I < 3; ++I)
		{
			const FVertexID Vertex = Mesh.CreateVertex();
			Attributes.GetVertexPositions()[Vertex] = Corners[I];
			Triangle[I] = Mesh.CreateVertexInstance(Vertex);
			Attributes.GetVertexInstanceNormals()[Triangle[I]] = Normal;
			Attributes.GetVertexInstanceTangents()[Triangle[I]] = Tangent;
			Attributes.GetVertexInstanceBinormalSigns()[Triangle[I]] = 1;
			Attributes.GetVertexInstanceUVs().Set(Triangle[I], 0, FVector2f(Corners[I].X, Corners[I].Y) * 0.01f);
		}
		Mesh.CreateTriangle(Groups[Paint], MakeArrayView(Triangle));
	}

	void Quad(FVector3f A, FVector3f B, FVector3f C, FVector3f D, const FVector3f& Inside, EPaint Paint)
	{
		Face(A, B, C, Inside, Paint);
		Face(A, C, D, Inside, Paint);
	}
};

void AddTwinPods(FAirframeMesh& Mesh, float Y, float Rear, float Front, float Radius)
{
	const float Length = Front - Rear;
	for (int32 Side : {-1, 1})
	{
		Mesh.AddBody(Side * Y, {
			{Rear,Radius*.60f,Radius*.50f,0,Exhaust}, {Rear+3,Radius*.76f,Radius*.65f,0,Exhaust},
			{Rear+7,Radius,Radius*.85f,0,Belly}, {Rear+Length*.58f,Radius,Radius,0,Panel},
			{Front-5,Radius*.73f,Radius*.74f,1,Hull}, {Front,Radius*.62f,Radius*.61f,1,Belly}
		});
	}
}

void Player(FAirframeMesh& M)
{
	M.AddBody(0, {{-62,7,4,1,Belly},{-42,11,7,1,Panel},{-8,13,8,1,Hull},{29,9,6,2,Hull},{59,3.5f,3,2,Hull},{72,.5f,.6f,2,Tip}});
	M.AddFoils(7,0,false, {{0,35,-40,0,4,Hull},{20,16,-37,0,3.6f,Hull},{34,3,-38,0,3,Stripe},{44,-6,-38,1,2.2f,Hull},{58,-20,-40,2,1.6f,Panel},{66,-29,-40,3,1,Tip}});
	M.AddFoils(4,2,false, {{0,-32,-62,0,2,Panel},{18,-42,-63,1,1.8f,Hull},{29,-53,-66,2,1,Stripe}});
	AddTwinPods(M, 16, -64, 14, 6);
	M.AddFoils(13,4,true, {{0,-23,-57,0,2.2f,Belly},{15,-36,-57,0,1.2f,Panel},{21,-43,-53,0,1,Stripe}});
	M.AddBody(0, {{-15,3,2,9,Belly},{-7,7,5,11,Glass},{4,8,6,12,Glass},{15,7,5,11,Glass},{18,6.5f,4.8f,10.8f,Panel},{29,5,3,9,Glass},{38,1.3f,1.3f,7,Hull}});
}

void Scout(FAirframeMesh& M)
{
	M.AddBody(0, {{-57,6,4,0,Exhaust},{-52,10,6,0,Belly},{-26,14,8,0,Panel},{10,13,8,1,Hull},{40,6,4,1,Hull},{59,.8f,1,2,Tip}});
	M.AddFoils(7,0,false, {{0,27,-38,0,4,Hull},{23,9,-36,0,3,Hull},{39,-4,-41,1,2.4f,Stripe},{49,-15,-48,1,1.6f,Panel},{55,-25,-51,2,1.1f,Hull}});
	M.AddFoils(6,2,true, {{0,-15,-50,0,2,Panel},{12,-29,-51,0,1.4f,Hull},{17,-36,-49,0,.8f,Stripe}});
	M.AddBody(0, {{-6,2,1,8,Belly},{4,7,5,10,Glass},{15,6,4,10,Glass},{31,1.2f,1,6.5f,Tip}});
}

void Gunship(FAirframeMesh& M)
{
	M.AddBody(0, {{-61,10,5,0,Belly},{-41,18,10,1,Panel},{-10,19,12,1,Hull},{21,16,9,2,Hull},{41,11,7,2,Hull},{50,3.5f,3,2,Tip}});
	M.AddFoils(10,-1,false, {{0,27,-38,0,5,Hull},{26,20,-35,0,4.6f,Hull},{40,17,-31,2,3.8f,Panel},{53,11,-28,3,3,Stripe},{64,1,-28,3,2,Hull},{69,-8,-25,3,1.6f,Tip}});
	M.AddFoils(10,2,false, {{0,-34,-61,0,3,Panel},{25,-37,-62,0,2.5f,Panel},{42,-49,-66,1,1.5f,Stripe}});
	AddTwinPods(M,36,-67,61,9.5f);
	M.AddFoils(34,6,true, {{0,-24,-63,0,2.8f,Belly},{16,-34,-59,0,1.7f,Hull},{20,-40,-55,0,1.4f,Tip}});
	M.AddBody(0, {{-18,4,1,12,Panel},{-7,11,5.7f,14,Glass},{11,10,5,13.4f,Glass},{18,9,3.6f,12,Panel},{31,3,1.6f,10,Glass}});
}

void Commander(FAirframeMesh& M)
{
	M.AddBody(0, {{-95,11,8,2,Exhaust},{-78,17,11,2,Belly},{-38,27,16,3,Panel},{9,28,17,4,Hull},{53,18,14,3,Hull},{84,9,8,3,Stripe},{110,1,1.5f,4,Tip}});
	M.AddFoils(12,0,false, {{0,64,-68,0,8,Hull},{23,50,-69,1,7.5f,Panel},{49,30,-71,4,6.5f,Hull},{67,13,-76,5,6,Stripe},{76,2,-78,5,4.8f,Tip},{94,-12,-89,6,4,Hull},{111,-33,-96,9,2.5f,Panel},{118,-50,-93,10,1.6f,Stripe}});
	M.AddFoils(11,3,false, {{0,-44,-82,0,4,Panel},{25,-59,-94,0,3.2f,Hull},{45,-74,-106,2,2,Stripe}});
	AddTwinPods(M, 43,-100,40,13);
	AddTwinPods(M, 85,-75,13,7);
	M.AddFoils(40,8,true, {{0,-28,-90,0,3.5f,Belly},{24,-48,-93,0,2.3f,Stripe},{33,-59,-89,0,1.8f,Tip}});
	M.AddBody(0, {{-16,4,2,19,Panel},{0,14,7,21,Glass},{24,15,8,21,Glass},{29,14,6.7f,20,Tip},{48,10,5,18,Glass},{65,2,1.5f,13,Hull}});
}

UStaticMesh* GetMesh(EAirframe Kind)
{
	const int32 Index = static_cast<int32>(Kind);
	static TWeakObjectPtr<UStaticMesh> Meshes[UE_ARRAY_COUNT(Liveries)];
	if (UStaticMesh* ExistingMesh = Meshes[Index].Get())
	{
		return ExistingMesh;
	}

	FAirframeMesh Builder;
	switch (Kind)
	{
	case EAirframe::Player: Player(Builder); break;
	case EAirframe::Scout: Scout(Builder); break;
	case EAirframe::Gunship: Gunship(Builder); break;
	case EAirframe::Commander: Commander(Builder); break;
	case EAirframe::Ace: Gunship(Builder); break;
	case EAirframe::Relay:
		// A broad crossbar on a tall mast reads from both the overhead and chase cameras.
		Builder.AddBody(0, {{-35,28,8,-10,Belly},{-26,40,12,-8,Panel},{24,40,12,-8,Hull},{35,27,8,-10,Panel}});
		Builder.AddBody(0, {{-5,5,30,19,Stripe},{5,5,30,19,Stripe}});
		Builder.AddFoils(0,39,false, {{0,12,-12,0,6,Tip},{28,9,-9,1,5,Hull},{55,6,-6,6,3,Stripe}});
		break;
	case EAirframe::Cargo:
		Builder.AddBody(0, {{-46,19,15,0,Belly},{-36,29,19,0,Panel},{-23,29,19,0,Stripe},
			{-17,29,19,0,Hull},{17,29,19,0,Hull},{24,29,19,0,Stripe},{36,29,19,0,Panel},{45,19,15,0,Belly}});
		AddTwinPods(Builder,33,-42,38,7);
		break;
	}

	UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	for (int32 I = 0; I < PaintCount; ++I)
	{
		UMaterialInterface* Material = UMaterial::GetDefaultMaterial(MD_Surface);
		if (Base)
		{
			UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Base, Mesh);
			Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor(Liveries[Index][I]));
			Material = Paint;
		}
		FStaticMaterial& Slot = Mesh->GetStaticMaterials().Emplace_GetRef(Material, PaintNames[I]);
		Slot.UVChannelData = FMeshUVChannelInfo(1.f);
	}
	UStaticMesh::FBuildMeshDescriptionsParams Options;
	Options.bFastBuild = true;
	Options.bCommitMeshDescription = false;
	Options.bMarkPackageDirty = false;
	if (!Mesh->BuildFromMeshDescriptions({ &Builder.Mesh }, Options))
	{
		return nullptr;
	}
	Meshes[Index] = Mesh;
	return Mesh;
}
}

FlightArt::EAirframe FlightArt::EnemyModel(EFlightFoe Foe, EFlightNode Node)
{
	if (Foe == EFlightFoe::Objective)
	{
		if (Node == EFlightNode::Relay) return EAirframe::Relay;
		return Node == EFlightNode::Elite ? EAirframe::Ace : EAirframe::Cargo;
	}
	if (Foe == EFlightFoe::Commander) return EAirframe::Commander;
	return Foe == EFlightFoe::Gunship ? EAirframe::Gunship : EAirframe::Scout;
}

void FlightArt::BuildAirframe(AActor& Owner, USceneComponent& Mount, EAirframe Kind)
{
	UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(&Owner);
	Body->SetMobility(EComponentMobility::Movable);
	Body->SetupAttachment(&Mount);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);
	Body->SetCanEverAffectNavigation(false);
	Body->SetStaticMesh(GetMesh(Kind));
	Owner.AddInstanceComponent(Body);
	Body->RegisterComponent();
}
