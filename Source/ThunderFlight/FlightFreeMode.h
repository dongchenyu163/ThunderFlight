#pragma once

#include "FlightRun.h"
#include "FlightArmory.h"

class UCameraComponent;
class UProceduralMeshComponent;
class UMaterialInterface;

struct FFreeFlightInput
{
	float Pitch = 0, Yaw = 0, Roll = 0;
	bool bBoost = false, bBrake = false, bFire = true;
};

struct FFreeEnemy
{
	int32 Id = 0;
	EFlightFoe Kind = EFlightFoe::Scout;
	FVector Position = FVector::ZeroVector, Velocity = FVector::ZeroVector;
	float HP = 0, MaxHP = 0, Age = 0, FireIn = 0;
	int32 Volley = 0;
	bool bElite = false;
	float Radius() const;
};

struct FFreeShot
{
	FFlightShotSpec Spec{};
	FVector Position = FVector::ZeroVector, Velocity = FVector::ZeroVector;
	EArmWeapon Weapon = EArmWeapon::None;
	TArray<int32, TInlineAllocator<5>> HitIds;
	bool bHostile = false;
};

class FFlightFreeMode
{
public:
	void Reset(AActor& Owner, USceneComponent& PlayerMesh, UCameraComponent& Camera, UMaterialInterface* Facet, int32 Seed);
	void ResetSimulation(int32 Seed);
	void SerializeSimulation(FArchive& Ar);
	void Step(float Dt, const FFreeFlightInput& Input, FFlightRun& Run);
	void Render(FFlightRun& Run);
	void Deactivate();

	FVector Position = FVector(0, 0, 820);
	FQuat Rotation = FQuat::Identity;
	float Speed = 800.f;
	TArray<FFreeEnemy> Enemies;
	TArray<FFreeShot> Shots;

private:
	struct FFlash
	{
		FVector Start, End, Velocity;
		FColor Color;
		float Life, Width;
	};

	TWeakObjectPtr<AActor> Owner;
	TWeakObjectPtr<USceneComponent> PlayerMesh, VisualRoot;
	TWeakObjectPtr<UCameraComponent> Camera;
	TWeakObjectPtr<UProceduralMeshComponent> Sky, FarSea, Tracers;
	TArray<TWeakObjectPtr<UProceduralMeshComponent>> SeaTiles;
	TMap<int32, TWeakObjectPtr<USceneComponent>> Models;
	FTransform OriginalCamera, OriginalPlayer;
	float OriginalFOV = 90;
	bool bOriginalPerspective = false;
	FVector CameraLocation = FVector::ZeroVector;
	FQuat CameraRotation = FQuat::Identity;
	FRandomStream Random;
	int32 NextId = 1, Sector = 1, VisualSector = 1;
	int32 LastRouteStep = 0;
	FVector CoverOrigin = FVector::ZeroVector;
	FVector2D CoverHeading = FVector2D(1, 0);
	double CoverEntry(FVector Start, FVector End) const;
	void AvoidCover(FVector& Point, float Clearance) const;
	float Timers[3] = {}, TurnBank = 0;
	TArray<FFlash> Flashes;

	void Fly(float Dt, const FFreeFlightInput& Input, FFlightRun& Run);
	void Spawn(EFlightFoe Kind, float Lane, bool bElite, FFlightRun& Run);
	void MoveEnemies(float Dt, FFlightRun& Run);
	void EnemyVolley(FFreeEnemy& Enemy, FFlightRun& Run, int32 Gun = INDEX_NONE);
	void FireWeapons(float Dt, bool bFire, FFlightRun& Run);
	void MoveShots(float Dt, FFlightRun& Run);
	void Hit(int32 Id, float Damage, FFlightRun& Run);
	void Burst(FVector Center, FColor Color, float Size, int32 Count);
	int32 Target(FVector Origin, FVector Direction, double MinimumDot, const FFreeShot* Exclude = nullptr,
		double MaxRange = TNumericLimits<double>::Max(), bool bVisibleOnly = true) const;
	void UpdateModels(FFlightRun& Run);
	void RenderShots(const FFlightRun& Run);
	void UpdateNavigation(FFlightRun& Run);
};
