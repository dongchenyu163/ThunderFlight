#include "FlightFreeMode.h"
#include "FlightCombat.h"

#include "Camera/CameraComponent.h"
#include "FlightArt.h"
#include "FlightCoast.h"
#include "FlightCover.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace
{
constexpr float SpatialScale = 3.f;
// The shared combat values use compact arcade coordinates. Convert every scene transform
// at this one boundary so a 138-unit fighter spans 13.8 m in the Unreal world.
constexpr float CmPerUnit = 10.f;
constexpr float MetersPerUnit = CmPerUnit / 100.f;
constexpr float Floor = 490.f, Ceiling = 6500.f;
constexpr float TerrainScale = 3.2f, TileX = 1800.f * TerrainScale, TileY = 3000.f * TerrainScale;
const FColor Hot(255, 128, 68), Cool(105, 247, 226);

FVector TurnToward(FVector Current, FVector Desired, double MaxRadians)
{
	Current = Current.GetSafeNormal();
	Desired = Desired.GetSafeNormal();
	if (Desired.IsNearlyZero()) return Current;
	if (Current.IsNearlyZero()) return Desired;
	const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(Current, Desired), -1., 1.));
	if (Angle <= MaxRadians) return Desired;
	FVector Axis = FVector::CrossProduct(Current, Desired).GetSafeNormal();
	if (Axis.IsNearlyZero()) Axis = Current.ToOrientationQuat().GetUpVector();
	return FQuat(Axis, MaxRadians).RotateVector(Current);
}

// Entry distance along a swept segment against a sphere. A mark behind a nearer foe cannot steal a hit.
bool Entry(const FVector& Start, const FVector& Delta, const FVector& Center, float Radius, double& Time)
{
	const FVector Offset = Start - Center;
	const double C = Offset.SizeSquared() - Radius * Radius;
	if (C <= 0) { Time = 0; return true; }
	const double A = Delta.SizeSquared(), B = FVector::DotProduct(Offset, Delta);
	const double Discriminant = B * B - A * C;
	if (B >= 0 || A < UE_SMALL_NUMBER || Discriminant < 0) return false;
	Time = (-B - FMath::Sqrt(Discriminant)) / A;
	return Time <= 1.;
}

struct FFreeFlightGeometry
{
	TArray<FVector> Vertices;
	TArray<int32> Indices;
	TArray<FLinearColor> Colors;
	void Tri(FVector A, FVector B, FVector C, FColor CA, FColor CB, FColor CC)
	{
		const int32 First = Vertices.Num();
		Vertices.Append({A,B,C});
		Indices.Append({First,First+1,First+2});
		Colors.Append({FLinearColor(CA), FLinearColor(CB), FLinearColor(CC)});
	}
	void Face(FVector A, FVector B, FVector C, FColor Color) { Tri(A,B,C,Color,Color,Color); }
	void Beam(FVector Start, FVector End, float Width, FColor Color, FVector View)
	{
		const FVector Along = (End - Start).GetSafeNormal();
		FVector Side = FVector::CrossProduct(Along, (View - Start).GetSafeNormal()).GetSafeNormal();
		if (Side.IsNearlyZero()) Side = Along.ToOrientationQuat().GetRightVector();
		const FVector Mid = FMath::Lerp(Start, End, .68);
		const FVector Vertical = FVector::CrossProduct(Along, Side).GetSafeNormal();
		Face(Start, Mid + Side * Width, End, Color);
		Face(Start, End, Mid - Side * Width, Color);
		// A second fin stays visible head-on during the incoming pass.
		Face(Mid + Side * Width, Mid - Side * Width, Mid + Vertical * Width, Color);
		Face(Mid + Side * Width, Mid - Side * Width, Mid - Vertical * Width, Color);
	}
	void Submit(UProceduralMeshComponent& Mesh)
	{
		Mesh.CreateMeshSection_LinearColor(0, Vertices, Indices, {}, {}, Colors, {}, false, false);
	}
};

template<class T>
T* Attach(AActor& Actor, USceneComponent* Parent)
{
	T* Component = NewObject<T>(&Actor);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetupAttachment(Parent);
	Actor.AddInstanceComponent(Component);
	Component->RegisterComponent();
	return Component;
}

void RemoveBranch(USceneComponent* Parent)
{
	if (!IsValid(Parent)) return;
	const auto Children = Parent->GetAttachChildren();
	for (USceneComponent* Child : Children) RemoveBranch(Child);
	Parent->DestroyComponent();
}

void BuildSky(UProceduralMeshComponent& Mesh)
{
	FFreeFlightGeometry Geo;
	constexpr int32 Segments = 48;
	constexpr float Radius = 90000.f;
	const float Heights[] = {-90,-10,-2,0,3,9,22,46,90};
	const FColor Ramp[] = {{33,83,94},{53,109,122},{104,155,164},{169,196,186},{184,207,191},{158,199,204},{105,166,193},{73,133,170},{51,100,148}};
	auto Point = [](float Yaw, float Pitch) { return FRotator(Pitch, Yaw, 0).Vector() * Radius; };
	for (int32 I = 0; I < Segments; ++I)
	{
		const float A = I * 360.f / Segments, B = (I+1) * 360.f / Segments;
		for (int32 J = 1; J < UE_ARRAY_COUNT(Heights); ++J)
		{
			const FVector P = Point(A,Heights[J-1]), Q = Point(B,Heights[J-1]);
			const FVector R = Point(B,Heights[J]), S = Point(A,Heights[J]);
			Geo.Tri(P,Q,R,Ramp[J-1],Ramp[J-1],Ramp[J]);
			Geo.Tri(P,R,S,Ramp[J-1],Ramp[J],Ramp[J]);
		}
	}
	// Distant ridgelines and cirrus keep orientation readable during rolls.
	FRandomStream Art(8439);
	constexpr int32 RidgePoints = 90;
	float Ridge[RidgePoints];
	for (int32 I=0; I<RidgePoints; ++I)
	{
		const float T = 2*PI*I/RidgePoints;
		const float Mass = .8f + FMath::Cos(T*2.f+.3f) + .95f*FMath::Sin(T*5.f+.2f) + .42f*FMath::Cos(T*11.f);
		Ridge[I] = FMath::Max(-.25f, Mass * float(Art.FRandRange(.68f,1.25f)));
	}
	for (int32 I=0; I<RidgePoints; ++I)
	{
		const int32 J=(I+1)%RidgePoints;
		const float A=360.f*I/RidgePoints, B=360.f*(I+1)/RidgePoints;
		const FVector P=Point(A,-1)*.94, Q=Point(B,-1)*.94, R=Point(B,Ridge[J])*.94, S=Point(A,Ridge[I])*.94;
		const FColor Slope = Ridge[I] < Ridge[J] ? FColor(143,173,174) : FColor(132,165,169);
		Geo.Face(P,Q,R,FColor(138,169,171));
		Geo.Face(P,R,S,Slope);
	}
	for (int32 I = 0; I < 35; ++I)
	{
		const float A = Art.FRandRange(0,360), H = Art.FRandRange(6,34), W = Art.FRandRange(2,10);
		const FVector L = Point(A-W,H)*.95, M = Point(A,H+Art.FRandRange(.4f,1.4f))*.95, R = Point(A+W,H+1)*.95;
		Geo.Face(L,M,R,FColor(206,222,212));
		Geo.Face(L,R,Point(A+W*.25f,H-.24f)*.95,FColor(187,211,206));
	}
	Geo.Submit(Mesh);
}

void BuildFarSea(UProceduralMeshComponent& Mesh, int32 Sector)
{
	FFreeFlightGeometry Geo;
	const FLinearColor Tints[] = {FLinearColor::White, {.74f,1.08f,.89f}, {.94f,.82f,1.25f}, {1.12f,.55f,1.04f}};
	const auto Water = [&](FVector Point)
	{
		const float Cross = FMath::Abs(float(FMath::GridSnap(Point.Y,double(TileY))-Point.Y)) / TerrainScale;
		const float Shore = FMath::SmoothStep(310.f,1300.f,Cross);
		const FLinearColor Base = FMath::Lerp(FLinearColor(FColor(24,64,78)),FLinearColor(FColor(39,90,96)),Shore)
			* Tints[FMath::Clamp(Sector-1,0,3)];
		const float Air = FMath::SmoothStep(16500.f,87000.f,float(Point.Size2D()));
		return FMath::Lerp(Base,FLinearColor(FColor(161,189,182)),Air).ToFColor(true);
	};
	// The near coastline repeats along Y. Keep its deep-water channel and shelf colors
	// aligned with the far water on every heading, including flight across the tile edge.
	for (int32 X=-16; X<16; ++X)
	{
		for (int32 Y=-60; Y<60; ++Y)
		{
			const FVector A(X*TileX,Y*TileY/6.f,0), B=A+FVector(TileX,0,0);
			const FVector C=B+FVector(0,TileY/6.f,0), D=A+FVector(0,TileY/6.f,0);
			const FColor CA=Water(A),CB=Water(B),CC=Water(C),CD=Water(D);
			Geo.Tri(A,B,C,CA,CB,CC);
			Geo.Tri(A,C,D,CA,CC,CD);
		}
	}
	Geo.Submit(Mesh);
}

FColor ShotColor(EArmWeapon Kind)
{
	switch (Kind)
	{
	case EArmWeapon::Fan: return FColor(137,234,255);
	case EArmWeapon::Seeker: return FColor(255,221,112);
	case EArmWeapon::Lance: return FColor(124,186,255);
	case EArmWeapon::Arc: return FColor(222,165,255);
	case EArmWeapon::Plasma: return FColor(255,162,84);
	default: return Cool;
	}
}
}

float FFreeEnemy::Radius() const
{
	if (Kind == EFlightFoe::Commander) return 189.f;
	return bElite ? 86.f : Kind == EFlightFoe::Gunship ? 73.f : 53.f;
}

void FFlightFreeMode::ResetSimulation(int32 Seed)
{
	Enemies.Reset(); Shots.Reset(); Flashes.Reset();
	Random.Initialize(Seed);
	Position = {0,0,820};
	Rotation = FQuat::Identity;
	Speed = 800; TurnBank = 0; NextId = 1; Sector = 1; VisualSector = 1;
	LastRouteStep = 0;
	CoverOrigin = Position;
	CoverHeading = FVector2D(1, 0);
	for (float& Timer : Timers) Timer = 0;
	CameraLocation = Position + FVector(-390,0,98);
	CameraRotation = FRotator(-5,0,0).Quaternion();
}

void FFlightFreeMode::Reset(AActor& InOwner, USceneComponent& InPlayer, UCameraComponent& InCamera, UMaterialInterface* Facet, int32 Seed)
{
	Deactivate();
	ResetSimulation(Seed);
	Owner = &InOwner; PlayerMesh = &InPlayer; Camera = &InCamera;
	OriginalCamera = InCamera.GetRelativeTransform();
	OriginalPlayer = InPlayer.GetRelativeTransform();
	OriginalFOV = InCamera.FieldOfView;
	bOriginalPerspective = InCamera.ProjectionMode == ECameraProjectionMode::Perspective;
	VisualRoot = Attach<USceneComponent>(InOwner, InOwner.GetRootComponent());
	VisualRoot->SetWorldTransform(FTransform(FQuat::Identity,FVector::ZeroVector,FVector(CmPerUnit)));
	auto Geometry = [&]()
	{
		auto* Mesh = Attach<UProceduralMeshComponent>(InOwner, VisualRoot.Get());
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetCastShadow(false);
		Mesh->SetMaterial(0, Facet);
		return Mesh;
	};
	Sky = Geometry();
	BuildSky(*Sky.Get());
	FarSea = Geometry();
	BuildFarSea(*FarSea.Get(),Sector);
	Tracers = Geometry();
	for (int32 I = 0; I < 9; ++I)
	{
		auto* Mesh = Geometry();
		FlightCoast::BuildStrip(*Mesh,I%3);
		Mesh->SetRelativeScale3D(FVector(TerrainScale));
		SeaTiles.Add(Mesh);
	}
	InCamera.SetProjectionMode(ECameraProjectionMode::Perspective);
	InCamera.SetFieldOfView(79);
	InCamera.SetWorldLocationAndRotation(CameraLocation*CmPerUnit,CameraRotation);
	InPlayer.SetWorldLocationAndRotation(Position*CmPerUnit,Rotation);
	InPlayer.SetWorldScale3D(FVector(CmPerUnit));
	InPlayer.SetVisibility(true,true);
}

void FFlightFreeMode::SerializeSimulation(FArchive& Ar)
{
	int32 Seed = Random.GetCurrentSeed();
	Ar << Position << Rotation << Speed << TurnBank << CameraLocation << CameraRotation << NextId << Sector
		<< LastRouteStep << CoverOrigin << CoverHeading << Seed;
	for (float& Timer : Timers) Ar << Timer;
	if (Ar.IsLoading()) Random.Initialize(Seed);
	using namespace FlightCombat;
	SerializeList(Ar, Enemies, 256, [&](FFreeEnemy& E)
	{
		Ar << E.Id << E.Kind << E.Position << E.Velocity << E.HP << E.MaxHP << E.Age << E.FireIn << E.Volley << E.bElite;
	});
	SerializeList(Ar, Shots, 8192, [&](FFreeShot& S)
	{
		SerializeShot(Ar, S.Spec);
		Ar << S.Position << S.Velocity << S.Weapon << S.bHostile;
		SerializeList(Ar, S.HitIds, 256, [&](int32& Id) { Ar << Id; });
	});
	SerializeList(Ar, Flashes, 8192, [&](FFlash& F)
	{
		Ar << F.Start << F.End << F.Velocity << F.Color << F.Life << F.Width;
	});
}

void FFlightFreeMode::Deactivate()
{
	if (Camera.IsValid())
	{
		Camera->SetProjectionMode(bOriginalPerspective ? ECameraProjectionMode::Perspective : ECameraProjectionMode::Orthographic);
		Camera->SetFieldOfView(OriginalFOV);
		Camera->SetRelativeTransform(OriginalCamera);
	}
	if (PlayerMesh.IsValid()) PlayerMesh->SetRelativeTransform(OriginalPlayer);
	RemoveBranch(VisualRoot.Get());
	Models.Reset(); SeaTiles.Reset(); VisualRoot.Reset(); Sky.Reset(); FarSea.Reset(); Tracers.Reset();
	Camera.Reset(); PlayerMesh.Reset(); Owner.Reset();
	Enemies.Reset(); Shots.Reset(); Flashes.Reset();
}

void FFlightFreeMode::Fly(float Dt, const FFreeFlightInput& Input, FFlightRun& Run)
{
	const float Cruise = Input.bBrake ? 390.f : Input.bBoost ? 1450.f : 800.f;
	Speed = FMath::FInterpTo(Speed,Cruise,Dt,2.4f);
	const float Turn = (Input.bBrake ? 90.f : Input.bBoost ? 55.f : 72.f) * Run.TurnMultiplier();
	const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(Input.Yaw * Turn * Dt));
	const FQuat Local = FRotator(Input.Pitch * Turn * Dt, 0, Input.Roll * 135.f * Dt).Quaternion();
	Rotation = (Yaw * Rotation * Local).GetNormalized();
	Position += Rotation.GetForwardVector() * Speed * Dt;
	if (FMath::Abs(Input.Yaw) > .1f) Run.SlideSign = FMath::Sign(Input.Yaw);
	if (Run.DodgeTime > 0 || Run.SlideTime > 0)
		Position += Rotation.GetRightVector() * Run.SlideSign * (Run.SlideTime > 0 ? 1750.f : 1050.f) * Dt;
	if (Position.Z < Floor || Position.Z > Ceiling)
	{
		Position.Z = FMath::Clamp(Position.Z, double(Floor), double(Ceiling));
		FRotator Level = Rotation.Rotator();
		Level.Pitch = FMath::FInterpTo(Level.Pitch, 0.f, Dt, 4.f);
		Rotation = Level.Quaternion();
	}
	AvoidCover(Position, 32.f);
	TurnBank = FMath::FInterpTo(TurnBank,Input.Yaw*21.f,Dt,5.f);
	FVector Eye = Position + Rotation.RotateVector(FVector(-390,0,98));
	// A vertical recovery at sea level can put the chase camera below an island's treetops.
	Eye.Z = FMath::Max(Eye.Z, 466.);
	AvoidCover(Eye, 16.f);
	CameraLocation = FMath::VInterpTo(CameraLocation, Eye, Dt, 13.f);
	const FQuat Look = Rotation * FRotator(-5,0,TurnBank*.24f).Quaternion();
	CameraRotation = FQuat::Slerp(CameraRotation, Look, FMath::Clamp(Dt*12.f,0.f,1.f)).GetNormalized();
}

void FFlightFreeMode::Spawn(EFlightFoe Kind, float Lane, bool bElite, FFlightRun& Run)
{
	FFreeEnemy& Foe = Enemies.AddDefaulted_GetRef();
	Foe.Id = NextId++; Foe.Kind = Kind; Foe.bElite = bElite;
	Foe.MaxHP = Foe.HP = Run.EnemyHealth(Kind, bElite);
	const FVector Fwd = Rotation.GetForwardVector();
	const float Alt = (Foe.Id == 1 || Kind == EFlightFoe::Commander) ? 0 : Random.FRandRange(-210.f,210.f);
	Foe.Position = Position + Fwd * (Kind == EFlightFoe::Commander ? 3150.f : 2380.f) + Rotation.GetRightVector()*Lane*1.65f + Rotation.GetUpVector()*Alt;
	Foe.Position.Z = FMath::Clamp(Foe.Position.Z, double(Floor+60), double(Ceiling-60));
	AvoidCover(Foe.Position, Foe.Radius() + 10.f);
	Foe.Velocity = (-Fwd + Rotation.GetRightVector()*.13f).GetSafeNormal() * (Kind == EFlightFoe::Scout ? 320.f : 240.f);
	Foe.FireIn = Random.FRandRange(1.4f,2.3f);
}

double FFlightFreeMode::CoverEntry(FVector Start, FVector End) const
{
	if (LastRouteStep == 0 || Sector != 1) return 2.;
	double First = 2.;
	for (int32 Rock = 0; Rock < FlightCover::Count; ++Rock)
		First = FMath::Min(First, FlightCover::Entry(Start, End, FlightCover::Airspace(Rock, CoverOrigin, CoverHeading)));
	return First;
}

void FFlightFreeMode::AvoidCover(FVector& Point, float Clearance) const
{
	if (LastRouteStep == 0 || Sector != 1) return;
	for (int32 Rock = 0; Rock < FlightCover::Count; ++Rock)
	{
		const auto Pillar = FlightCover::Airspace(Rock, CoverOrigin, CoverHeading);
		if (Point.Z > Pillar.Top + Clearance) continue;
		const FVector2D XY = FlightCover::Outside(FVector2D(Point), Pillar, Clearance);
		Point.X = XY.X;
		Point.Y = XY.Y;
	}
}

int32 FFlightFreeMode::Target(FVector Origin, FVector Direction, double MinimumDot, const FFreeShot* Exclude,
	double MaxRange, bool bVisibleOnly) const
{
	int32 Best = INDEX_NONE;
	double Score = -DBL_MAX;
	for (int32 I = 0; I < Enemies.Num(); ++I)
	{
		const FFreeEnemy& Foe = Enemies[I];
		if (Exclude && Exclude->HitIds.Contains(Foe.Id)) continue;
		const FVector Delta = Foe.Position - Origin;
		const double D = Delta.Size(), Dot = FVector::DotProduct(Delta.GetSafeNormal(), Direction);
		if (Dot < MinimumDot || D > MaxRange || (bVisibleOnly && CoverEntry(Origin, Foe.Position) <= 1.)) continue;
		const double Priority = Dot - FMath::Min(D / 17000., .75) + (Foe.Kind == EFlightFoe::Commander ? .05 : 0);
		if (Priority > Score) { Best = I; Score = Priority; }
	}
	return Best;
}

void FFlightFreeMode::EnemyVolley(FFreeEnemy& Foe, FFlightRun& Run, int32 Gun)
{
	if (Gun == 2 && CoverEntry(Foe.Position, Position) <= 1.) return;
	if (Run.bSortie && Run.DecoyTime > 0 && (Foe.Kind == EFlightFoe::Scout || Gun == 2))
	{
		Run.DecoyTime = 0;
		return;
	}
	const bool Boss = Foe.Kind == EFlightFoe::Commander;
	const bool Fan = Boss || Foe.bElite;
	const bool Surge = Boss && Foe.HP < Foe.MaxHP * .5f;
	const double Distance = FVector::Dist(Foe.Position,Position);
	const float ShotSpeed = Boss ? 1080.f : Foe.bElite ? 950.f : 840.f;
	const float Lead = FMath::Min(float(Distance)/ShotSpeed, .65f) * (Boss ? .65f : .3f);
	const FVector Aim = (Position + Rotation.GetForwardVector()*Speed*Lead - Foe.Position).GetSafeNormal();
	const FVector Right = Aim.ToOrientationQuat().GetRightVector(), Up = Aim.ToOrientationQuat().GetUpVector();
	const int32 Half = Fan ? (Surge ? 2 : 1) : 0;
	for (int32 I = -Half; I <= Half; ++I)
	{
		const FVector Dir = (Aim + (Foe.Volley % 2 ? Up : Right)*I*(Boss ? .10 : .14)).GetSafeNormal();
		FFreeShot& S = Shots.AddDefaulted_GetRef();
		S.bHostile = true; S.Position = Foe.Position + Dir*Foe.Radius();
		if (Gun == 0 || Gun == 1) S.Position += Foe.Velocity.ToOrientationQuat().GetRightVector() * (Gun == 0 ? -134. : 134.);
		S.Velocity = Dir*ShotSpeed; S.Spec.Life = 5.f; S.Spec.Damage = Boss ? 15.f : Foe.bElite ? 12.f : 9.f;
	}
	++Foe.Volley;
}

void FFlightFreeMode::MoveEnemies(float Dt, FFlightRun& Run)
{
	for (int32 I=Enemies.Num()-1; I>=0; --I)
	{
		FFreeEnemy& Foe = Enemies[I];
		Foe.Age += Dt; Foe.FireIn -= Dt;
		const bool Boss = Foe.Kind == EFlightFoe::Commander;
		const EFlightRole Role = Run.bSortie ? FlightCombat::Role(Foe.Kind, Foe.Id) : EFlightRole::Other;
		const bool bObjective = Foe.Kind == EFlightFoe::Objective;
		const FVector Delta = Position - Foe.Position;
		const double Distance = Delta.Size();
		if (bObjective && !Foe.bElite)
		{
			// A stationary mast/crate stays at its charted location. A transport has a visible heading.
			if (Run.SortieNode != EFlightNode::Transport) Foe.Velocity = FVector::ZeroVector;
			Foe.Position += Foe.Velocity * Dt;
			Foe.Position.Z = FMath::Clamp(Foe.Position.Z, double(Floor + 10), double(Ceiling));
			AvoidCover(Foe.Position, Foe.Radius());
			if (Distance < Foe.Radius() + 32.f) Run.TakeHit(12.f);
			continue;
		}
		const bool bLeave = !Boss && !bObjective && Foe.Age > (Foe.bElite ? 20.f : 16.f);
		if (bLeave && (Distance > 4950. || Foe.Age > 24.f)) { Enemies.RemoveAtSwap(I); continue; }
		FVector Aim = Delta.GetSafeNormal();
		const FVector Side = Aim.ToOrientationQuat().GetRightVector();
		const float Hand = Foe.Id % 2 ? 1.f : -1.f;
		if (bLeave) Aim = -Aim + Side*.55;
		else if (Boss)
		{
			// Circle outside the player's turn radius, then close distance if the pilot flies away.
			const double Radial = FMath::Clamp((Distance - 1660.) / 1350., -.85, 1.);
			Aim = Aim*Radial + Side*Hand*(Distance > 3900 ? .13 : .89);
			Aim.Z += .22*FMath::Sin(Foe.Age*.5f);
		}
		else
		{
			Aim += Side * (Foe.Kind == EFlightFoe::Scout ? .46 : .25) * FMath::Sin(Foe.Age + Foe.Id*.7f);
			Aim.Z += .17*FMath::Sin(Foe.Age * .7f + Foe.Id*.8f);
		}
		float Pace = bLeave ? 950.f : (Boss || bObjective) ? (Distance > 3900 ? 1580.f : 395.f) :
			(Distance > 4100 ? 1000.f : Foe.Kind == EFlightFoe::Scout ? 430.f : 310.f);
		if (!bLeave && Role == EFlightRole::Pursuit)
			Aim = Position - Rotation.GetForwardVector()*360.f + Side*Hand*160.f - Foe.Position;
		if (Role == EFlightRole::Charger && Foe.Age < 3.45f)
		{
			if (Foe.Age < 1.15f) Aim = Delta;
			else
			{
				Aim = Foe.Velocity;
				Pace = Foe.Age < 2.1f ? 280.f : 2400.f;
				if (Foe.Age < 2.1f && Run.HUD.BossHP <= 0) Run.HUD.ManeuverHint = TEXT("冲刺预警 · 移出箭头航道");
			}
		}
		const float Turn = Role == EFlightRole::Shield ? 26.f : Boss ? 55.f : 48.f;
		const FVector Dir = TurnToward(Foe.Velocity, Aim, FMath::DegreesToRadians(Turn*Dt));
		Foe.Velocity = Dir*FMath::FInterpTo(float(Foe.Velocity.Size()),Pace,Dt,1.f);
		Foe.Position += Foe.Velocity*Dt;
		Foe.Position.Z = FMath::Clamp(Foe.Position.Z,double(Floor+10),double(Ceiling));
		AvoidCover(Foe.Position, Foe.Radius());
		if (Role == EFlightRole::Flagship)
		{
			Run.HUD.ManeuverHint = FlightCombat::FlagshipWarning(Foe.Age, Run.bSupportDisabled, Run.TurretHP);
			const int32 Gun = FlightCombat::FlagshipVolley(Foe.Age, Dt, Run.bSupportDisabled, Run.TurretHP);
			if (Gun != INDEX_NONE && Distance < 4000) EnemyVolley(Foe, Run, Gun);
		}
		else if (Role == EFlightRole::Repair)
		{
			if (FlightCombat::PulseCrossed(Foe.Age, Dt, 2.3f) || FlightCombat::PulseCrossed(Foe.Age, Dt, 4.6f)
				|| FlightCombat::PulseCrossed(Foe.Age, Dt, 6.9f))
			{
				FFreeEnemy* Recipient = nullptr;
				for (auto& Ally : Enemies)
					if (Ally.Id != Foe.Id && Ally.HP < Ally.MaxHP && Ally.Kind != EFlightFoe::Objective
						&& FVector::DistSquared(Ally.Position, Foe.Position) <= FMath::Square(1170.f)
						&& CoverEntry(Foe.Position, Ally.Position) > 1.
						&& (!Recipient || Ally.HP / Ally.MaxHP < Recipient->HP / Recipient->MaxHP))
						Recipient = &Ally;
				if (Recipient)
				{
					Recipient->HP = FMath::Min(Recipient->MaxHP, Recipient->HP + 10.f);
					Flashes.Add({Foe.Position, Recipient->Position, FVector::ZeroVector, FColor(115,255,175), .6f, 11.f});
				}
			}
		}
		else if (Role != EFlightRole::Charger && Foe.FireIn <= 0 && !bLeave && Distance < 3550)
		{
			EnemyVolley(Foe, Run);
			Foe.FireIn = Boss ? (Foe.HP < Foe.MaxHP*.5f ? 1.35f : 2.1f) : Random.FRandRange(3.6f,5.6f);
		}
		if (Distance < Foe.Radius() + 32.f) Run.TakeHit(Boss ? 22.f : 14.f);
	}
}

void FFlightFreeMode::FireWeapons(float Dt, bool bFire, FFlightRun& Run)
{
	const FVector Forward = Rotation.GetForwardVector();
	const float AimDegrees = Run.bSortie && Run.bStabilityModule ? 14.f : 10.5f;
	const int32 AimIndex = Target(Position, Forward, FMath::Cos(FMath::DegreesToRadians(AimDegrees)));
	for (int32 I = 0; I < FFlightArmory::SlotCount; ++I)
	{
		Timers[I] = FMath::Max(0.f,Timers[I]-Dt);
		if (Run.bSortie)
		{
			bool bHasLock = true;
			if (Run.Armory.Slots[I].Kind == EArmWeapon::Seeker)
			{
				const int32 Lock = Target(Position, Forward, FlightCombat::LockDot(Run.bLockModule), nullptr,
					SpatialScale * (Run.bLockModule ? 1350.f : 950.f));
				bHasLock = Enemies.IsValidIndex(Lock);
			}
			if (!Run.TrySortieWeapon(I, bHasLock)) continue;
		}
		else if (!bFire || Timers[I]>0 || Run.Armory.Slots[I].Kind == EArmWeapon::None) continue;
		TArray<FFlightShotSpec> Volley;
		Run.Armory.MakeVolley(I,Run.Dice,Volley);
		for (FFlightShotSpec Spec : Volley)
		{
			FFreeShot& Shot = Shots.AddDefaulted_GetRef();
			Shot.Weapon = Spec.Kind;
			if (Run.bSortie && Run.bStabilityModule) Spec.Yaw *= FlightCombat::StabilizedSpread;
			if (Run.bSortie && Run.bLockModule) Spec.TurnRate *= 1.35f;
			Spec.Speed *= SpatialScale; Spec.ChainRange *= SpatialScale; Spec.SplashRadius *= SpatialScale;
			Shot.Spec = Spec;
			Shot.Position = Position + Forward*70 + Rotation.GetRightVector()*Spec.Offset*SpatialScale;
			FVector Aim = Forward;
			if (Enemies.IsValidIndex(AimIndex))
			{
				const FFreeEnemy& Foe = Enemies[AimIndex];
				const double Time = FMath::Clamp(FVector::Dist(Shot.Position,Foe.Position)/FMath::Max(1.f,Spec.Speed),0.,1.);
				// Let a deliberate sight line through the flagship's silhouette reach either gun.
				double AlongSight;
				const bool bSightOnHull = Run.bSortie && Foe.Kind == EFlightFoe::Commander
					&& Entry(Shot.Position, Forward*6000., Foe.Position, Foe.Radius(), AlongSight);
				if (!bSightOnHull)
					Aim = TurnToward(Forward, Foe.Position + Foe.Velocity*Time - Shot.Position, FMath::DegreesToRadians(AimDegrees));
			}
			Aim = FQuat(Rotation.GetUpVector(),FMath::DegreesToRadians(Spec.Yaw)).RotateVector(Aim);
			Shot.Velocity = Aim*Spec.Speed;
		}
		if (I==0) Run.Cues.AddUnique(EFlightCue::Fire);
		if (!Run.bSortie) Timers[I] = Run.Armory.Cooldown(I);
	}
}

void FFlightFreeMode::Burst(FVector Center, FColor Color, float Size, int32 Count)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector Direction = Random.VRand();
		const float Radius = Random.FRandRange(.12f,.7f)*Size;
		Flashes.Add({Center + Direction*Radius, Center + Direction*(Radius + Size*.21f), Direction*Random.FRandRange(80,230),
			I % 3 ? Color : FColor(255,236,179), float(Random.FRandRange(.15f,.39f)), FMath::Max(2.f,Size*.055f)});
	}
}

void FFlightFreeMode::Hit(int32 Id, float Damage, FFlightRun& Run)
{
	if (Run.HUD.Phase != EThunderHUDPhase::Flying) return;
	const int32 Index = Enemies.IndexOfByPredicate([Id](const FFreeEnemy& E) { return E.Id == Id; });
	if (Index == INDEX_NONE) return;
	FFreeEnemy& Foe = Enemies[Index];
	const double Facing = FVector::DotProduct(Foe.Velocity.GetSafeNormal(), (Position - Foe.Position).GetSafeNormal());
	Foe.HP -= Run.ResolveArmor(Damage, Foe.Kind, Foe.Id, Foe.Age, Facing);
	Run.Cues.AddUnique(EFlightCue::Hit);
	if (Foe.Kind == EFlightFoe::Commander) Run.HUD.BossHP = FMath::Max(Foe.HP,0.f);
	if (Foe.HP > 0) return;
	Burst(Foe.Position,Hot,Foe.Radius()*1.1f,Foe.Kind == EFlightFoe::Commander ? 34 : 14);
	Run.AwardKill(Foe.Kind,Foe.bElite);
	Enemies.RemoveAtSwap(Index);
}

void FFlightFreeMode::MoveShots(float Dt, FFlightRun& Run)
{
	for (int32 I = Shots.Num()-1; I >= 0 && Run.HUD.Phase == EThunderHUDPhase::Flying; --I)
	{
		FFreeShot& S = Shots[I];
		const FVector Start = S.Position;
		S.Spec.Life -= Dt;
		if (S.Spec.TurnRate > 0)
		{
			const int32 Seek = Target(Start,S.Velocity.GetSafeNormal(),-.58,&S);
			if (Seek != INDEX_NONE)
			{
				const FVector Aim = Enemies[Seek].Position - Start;
				S.Velocity = TurnToward(S.Velocity,Aim,FMath::DegreesToRadians(S.Spec.TurnRate*Dt))*S.Spec.Speed;
			}
		}
		FVector Delta = S.Velocity*Dt;
		const double Obstruction = CoverEntry(Start, Start + Delta);
		if (Obstruction <= 1.) Delta *= Obstruction;
		S.Position += Delta;
		bool Remove = S.Spec.Life <= 0;
		if (S.bHostile)
		{
			double T;
			if (Entry(Start,Delta,Position,36.f,T))
			{
				if (Run.Invincible <= 0) Burst(Position,Cool,60,12);
				Run.TakeHit(S.Spec.Damage);
				Remove = true;
			}
		}
		else
		{
			struct FContact { int32 Id; double T; };
			TArray<FContact, TInlineAllocator<8>> Contacts;
			for (const FFreeEnemy& Foe : Enemies)
			{
				double T;
				if (!S.HitIds.Contains(Foe.Id) && Entry(Start,Delta,Foe.Position,Foe.Radius()+6.f,T))
					Contacts.Add({Foe.Id,T});
			}
			Contacts.Sort([](const FContact& A,const FContact& B) { return A.T < B.T; });
			for (const FContact& Contact : Contacts)
			{
				if (S.HitIds.Contains(Contact.Id) || Run.HUD.Phase != EThunderHUDPhase::Flying) continue;
				auto* TargetFoe = Enemies.FindByPredicate([&](const FFreeEnemy& Foe){ return Foe.Id == Contact.Id; });
				if (!TargetFoe) continue;
				const FVector Impact = Start + Delta*Contact.T;
				const FColor Tint = S.Spec.bCritical ? FColor(255,225,108) : ShotColor(S.Weapon);
				Burst(Impact,Tint,24,4);
				S.HitIds.Add(Contact.Id);
				const float Range = FVector::Dist(Position, TargetFoe->Position) / SpatialScale;
				const bool bBoss = TargetFoe->Kind == EFlightFoe::Commander;
				const double Side = FVector::DotProduct(Impact - TargetFoe->Position, TargetFoe->Velocity.ToOrientationQuat().GetRightVector());
				const int32 Turret = Side < 0 ? 0 : 1;
				const bool bTurret = Run.bSortie && bBoss && FMath::Abs(Side) >= 80. && Run.TurretHP[Turret] > 0;
				const bool bExposed = bBoss && !bTurret && FlightCombat::CoreExposed(TargetFoe->Age);
				const bool bArmored = (bBoss && !bExposed) || (FlightCombat::Role(TargetFoe->Kind, Contact.Id) == EFlightRole::Shield
					&& FVector::DotProduct(TargetFoe->Velocity.GetSafeNormal(), (Position - TargetFoe->Position).GetSafeNormal()) > .55);
				const float Direct = Run.Armory.DirectHit(S.Spec, S.Spec.Damage, Range, Contact.Id, bExposed, bArmored, bBoss, TargetFoe->FireIn);
				if (S.Spec.bCritical) Run.RecordCritical(Direct);
				const int32 PreviousKills = Run.HUD.Kills;
				if (bTurret)
				{
					Run.TurretHP[Turret] = FMath::Max(0.f, Run.TurretHP[Turret] - Direct);
					if (Run.TurretHP[Turret] == 0) Burst(Impact, Hot, 100, 18);
				}
				else Hit(Contact.Id,Direct,Run);
				if (Run.HUD.Kills > PreviousKills) Run.Armory.OnDirectKill(S.Spec, Range, Run.FlightTime, Run.Heat);
				if (S.Spec.SplashRadius > 0 && Run.HUD.Phase == EThunderHUDPhase::Flying)
				{
					Burst(Impact, FColor(255,173,76), S.Spec.SplashRadius, 11);
					TArray<int32,TInlineAllocator<8>> Nearby;
					for (const FFreeEnemy& Other : Enemies)
					{
						if (!S.HitIds.Contains(Other.Id) && FVector::DistSquared(Other.Position,Impact) <= FMath::Square(S.Spec.SplashRadius+Other.Radius()))
							Nearby.Add(Other.Id);
					}
					for (int32 Id : Nearby) { S.HitIds.Add(Id); Hit(Id,S.Spec.Damage*S.Spec.SplashScale,Run); }
				}
				FVector Arc = Impact;
				int32 Hops = 0;
				const double MaxRangeSq = FMath::Square(S.Spec.ChainRange);
				for (; Hops < S.Spec.Chain && Run.HUD.Phase == EThunderHUDPhase::Flying; ++Hops)
				{
					const FFreeEnemy* Nearest = nullptr;
					double RangeSq = MaxRangeSq;
					for (const FFreeEnemy& Other : Enemies)
					{
						const double D = FVector::DistSquared(Other.Position,Arc);
						if (S.HitIds.Contains(Other.Id) || D > MaxRangeSq || CoverEntry(Arc, Other.Position) <= 1.) continue;
						if (Run.Armory.IsMarked(Other.Id)) { Nearest = &Other; break; }
						if (D < RangeSq) { RangeSq=D; Nearest=&Other; }
					}
					if (!Nearest) break;
					const FVector End = Nearest->Position;
					const int32 Id = Nearest->Id;
					Flashes.Add({Arc,End,FVector::ZeroVector,FColor(212,161,255),.17f,7.f});
					S.HitIds.Add(Id);
					Hit(Id,S.Spec.Damage*S.Spec.ChainScale,Run);
					Arc=End;
				}
				if (S.Spec.VolleyId && Hops == 0 && S.Spec.Chain > 0 && Run.Armory.HasProtocol(EFlightProtocol::Discharge))
					Hit(Contact.Id, S.Spec.Damage * .25f, Run);
				Run.Armory.OnChainEnd(S.Spec, Hops, Run.FlightTime, Run.SkillCooldown);
				if (S.Spec.Pierce <= 0) { Remove=true; break; }
				--S.Spec.Pierce;
			}
		}
		if (Remove || Obstruction <= 1.) Shots.RemoveAtSwap(I);
	}
}

void FFlightFreeMode::Step(float Dt, const FFreeFlightInput& Input, FFlightRun& Run)
{
	if (Run.HUD.Phase != EThunderHUDPhase::Flying) return;
	if (Sector != Run.HUD.Sector || LastRouteStep != Run.RouteStep)
	{
		Sector = Run.HUD.Sector;
		LastRouteStep = Run.RouteStep;
		CoverOrigin = Position;
		CoverHeading = FVector2D(Rotation.GetForwardVector()).GetSafeNormal();
		if (CoverHeading.IsNearlyZero()) CoverHeading = FVector2D(1, 0);
		Enemies.Reset(); Shots.Reset(); Flashes.Reset();
	}
	Run.TickCampaign(Dt,Enemies.Num(),[&](EFlightFoe Kind,float Lane,bool bElite) { Spawn(Kind,Lane,bElite,Run); });
	if (Run.HUD.Phase != EThunderHUDPhase::Flying) return;
	Run.TickCombat(Dt);
	Fly(Dt,Input,Run);
	if (Run.HUD.ManeuverHint.IsEmpty() || !Run.bSortie)
		Run.HUD.ManeuverHint = Input.bBrake ? TEXT("减速转弯") : Input.bBoost ? TEXT("加力巡航") : TEXT("");
	MoveEnemies(Dt,Run);
	if (Run.HUD.Phase != EThunderHUDPhase::Flying) return;
	FireWeapons(Dt,Input.bFire,Run);
	MoveShots(Dt,Run);
	if (Run.bSortie && Run.HUD.ManeuverHint.IsEmpty() && Run.HUD.Phase == EThunderHUDPhase::Flying)
	{
		const int32 Index = Target(Position, Rotation.GetForwardVector(), -1.01);
		if (Enemies.IsValidIndex(Index))
			Run.HUD.ManeuverHint = FlightCombat::Callout(FlightCombat::Role(Enemies[Index].Kind, Enemies[Index].Id));
	}
	for (int32 I=Flashes.Num()-1; I>=0; --I)
	{
		auto& F = Flashes[I];
		F.Life -= Dt; F.Start += F.Velocity*Dt; F.End += F.Velocity*Dt;
		if (F.Life <= 0) Flashes.RemoveAtSwap(I);
	}
}

void FFlightFreeMode::UpdateModels(FFlightRun& Run)
{
	if (!Owner.IsValid() || !VisualRoot.IsValid()) return;
	const FQuat WingBank = FRotator(0,0,TurnBank).Quaternion();
	PlayerMesh->SetWorldLocationAndRotation(Position*CmPerUnit, Rotation*WingBank);
	PlayerMesh->SetVisibility(Run.HUD.HP > 0 && !(Run.Invincible > .05 && FMath::Fmod(Run.Invincible,.15f) > .12f), true);
	TSet<int32> Present;
	for (const FFreeEnemy& Foe : Enemies)
	{
		Present.Add(Foe.Id);
		auto& Mount = Models.FindOrAdd(Foe.Id);
		if (!Mount.IsValid())
		{
			Mount = Attach<USceneComponent>(*Owner.Get(),VisualRoot.Get());
			const auto Kind = FlightArt::EnemyModel(Foe.Kind, Run.SortieNode);
			FlightArt::BuildAirframe(*Owner.Get(),*Mount.Get(),Kind);
			Mount->SetRelativeScale3D(FVector(Foe.Kind == EFlightFoe::Commander ? 1.84 : Foe.bElite ? 1.42 : 1.1));
		}
		FRotator Heading = Foe.Velocity.Rotation();
		Heading.Roll = 16*FMath::Sin(Foe.Age*.7f+Foe.Id);
		Mount->SetRelativeLocationAndRotation(Foe.Position,Heading);
	}
	for (auto It=Models.CreateIterator();It;++It)
	{
		if (!Present.Contains(It.Key())) { RemoveBranch(It.Value().Get()); It.RemoveCurrent(); }
	}
}

void FFlightFreeMode::RenderShots(const FFlightRun& Run)
{
	FFreeFlightGeometry Geo;
	if (Run.HasIslandCover() && LastRouteStep > 0)
		for (int32 Rock = 0; Rock < FlightCover::Count; ++Rock)
			FlightCover::Mesh(FlightCover::Airspace(Rock, CoverOrigin, CoverHeading), 0.f,
				[&](FVector A, FVector B, FVector C, FColor Color) { Geo.Face(A, B, C, Color); });
	if (Run.bSortie)
	{
		const FVector Right = CameraRotation.GetRightVector(), Up = CameraRotation.GetUpVector();
		for (const FFreeEnemy& E : Enemies)
		{
			const EFlightRole Role = FlightCombat::Role(E.Kind, E.Id);
			const FVector Marker = E.Position + Up * (E.Radius() + 25.f);
			const bool bWeak = Role == EFlightRole::Flagship && FlightCombat::CoreExposed(E.Age);
			const FColor Color = bWeak ? FColor(115,255,195) : FColor(255,194,102);
			const auto Glyph = FlightCombat::Emblem(Role);
			auto Point = [&](FVector2D P) { return Marker + (Right*P.X + Up*P.Y)*24.; };
			for (int32 I = 1; I < Glyph.Num(); I += 2) Geo.Beam(Point(Glyph[I-1]), Point(Glyph[I]), 6, Color, CameraLocation);
			if (Role == EFlightRole::Charger && E.Age >= 1.15f && E.Age < 2.1f)
				for (int32 I = 1; I <= 6; ++I)
				{
					const FVector At = E.Position + E.Velocity.GetSafeNormal() * (I * 205.);
					Geo.Beam(At, At + E.Velocity.GetSafeNormal()*118., 12, Hot, CameraLocation);
				}
			if (Role == EFlightRole::Flagship)
				for (int32 I = 0; I < 2; ++I)
					if (Run.TurretHP[I] > 0)
					{
						const FVector At = E.Position + E.Velocity.ToOrientationQuat().GetRightVector()*(I ? 134. : -134.);
						Geo.Beam(At - Up*22, At + Up*22, 13, Hot, CameraLocation);
					}
		}
	}
	for (const FFreeShot& S : Shots)
	{
		const FVector Unit = S.Velocity.GetSafeNormal();
		const double Length = S.bHostile ? 46 : S.Weapon == EArmWeapon::Lance ? 140 : S.Weapon == EArmWeapon::Plasma ? 63 : 78;
		const float Width = S.bHostile ? 10 : S.Weapon == EArmWeapon::Plasma ? 13 : S.Weapon == EArmWeapon::Seeker ? 7 : 4.7f;
		const FColor Color = S.bHostile ? Hot : S.Spec.bCritical ? FColor(255,233,144) : ShotColor(S.Weapon);
		Geo.Beam(S.Position-Unit*Length,S.Position,Width,Color,CameraLocation);
	}
	for (const auto& F : Flashes) Geo.Beam(F.Start,F.End,F.Width,F.Color,CameraLocation);
	Geo.Submit(*Tracers.Get());
}

void FFlightFreeMode::UpdateNavigation(FFlightRun& Run)
{
	Run.HUD.AirSpeed = Speed * MetersPerUnit;
	Run.HUD.Altitude = Position.Z * MetersPerUnit;
	// Navigation continues to point toward obscured enemies; weapon lock requires clear sight.
	const int32 Index = Target(Position,Rotation.GetForwardVector(),-1.01,nullptr,TNumericLimits<double>::Max(),false);
	Run.HUD.bHasTarget = Enemies.IsValidIndex(Index);
	const auto* Pawn = Cast<APawn>(Owner.Get());
	const auto* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	int32 W = 0, H = 0;
	if (PC) PC->GetViewportSize(W,H);
	if (W<=0 || H<=0) return;

	// Project from the current simulated chase camera. PlayerCameraManager updates after pawn tick.
	auto Project = [&](FVector World)
	{
		const FVector Local = CameraRotation.UnrotateVector(World-CameraLocation);
		const double Aspect = Camera->bConstrainAspectRatio ? Camera->AspectRatio : double(W)/H;
		const double ProjectW = FMath::Min<double>(W,H*Aspect), ProjectH = ProjectW/Aspect;
		const double Focal = ProjectW*.5/FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView*.5));
		if (Local.X > 1)
			return FVector2D(.5 + Local.Y/Local.X*Focal/W, .5 - Local.Z/Local.X*Focal/H);
		FVector2D Direction(Local.Y / ProjectW, -Local.Z / ProjectH);
		if (!Direction.Normalize()) Direction = FVector2D(0,1);
		return FVector2D(.5,.5) + Direction*2.;
	};
	Run.HUD.AimUV = Project(Position + Rotation.GetForwardVector()*2600.);
	if (Run.HUD.bHasTarget)
	{
		const FVector Contact = Enemies[Index].Position;
		Run.HUD.TargetUV = Project(Contact);
		Run.HUD.TargetRange = FVector::Dist(Contact,Position)*MetersPerUnit;
	}
}

void FFlightFreeMode::Render(FFlightRun& Run)
{
	if (!Owner.IsValid() || !Camera.IsValid() || !PlayerMesh.IsValid() || !Tracers.IsValid()) return;
	Camera->SetWorldLocationAndRotation(CameraLocation*CmPerUnit,CameraRotation);
	Sky->SetRelativeLocation(CameraLocation);
	FarSea->SetRelativeLocation({FMath::GridSnap(CameraLocation.X,double(TileX)),FMath::GridSnap(CameraLocation.Y,double(TileY)),-12.});
	if (VisualSector != Sector)
	{
		for (int32 I=0;I<SeaTiles.Num();++I) FlightCoast::BuildStrip(*SeaTiles[I].Get(),I%3,Sector);
		BuildFarSea(*FarSea.Get(),Sector);
		VisualSector = Sector;
	}
	const int32 Col = FMath::FloorToInt(Position.X/TileX);
	const int32 Row = FMath::FloorToInt((Position.Y+TileY*.5)/TileY);
	for (int32 Y=Row-1;Y<=Row+1;++Y)
	{
		for (int32 X=Col-1;X<=Col+1;++X)
		{
			const int32 Index = ((Y%3+3)%3)*3 + (X%3+3)%3;
			SeaTiles[Index]->SetRelativeLocation({X*double(TileX),Y*double(TileY),190*TerrainScale});
		}
	}
	UpdateModels(Run);
	RenderShots(Run);
	UpdateNavigation(Run);
}
