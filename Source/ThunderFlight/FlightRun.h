#pragma once

#include "CoreMinimal.h"
#include "FlightArmory.h"
#include "ThunderHUD.h"

enum class EFlightFoe : uint8 { Scout, Gunship, Commander, Objective };
enum class EFlightNode : uint8 { Patrol, Salvage, Transport, Service, Relay, Elite, Flagship };
enum class EFlightShot : uint8 { Pulse, Fan, Seeker, Lance, Arc, Plasma, Hostile };
enum class EFlightCue : uint8 { Fire, Hit, Burst, Damage, Upgrade, Victory };

struct FFlightEnemy
{
	int32 Id = 0;
	EFlightFoe Kind = EFlightFoe::Scout;
	FVector2D Pos = FVector2D::ZeroVector;
	float Lane = 0, HP = 0, MaxHP = 0, Age = 0, FireIn = 0;
	int32 Pattern = 0;
	bool bElite = false;
	float Radius() const;
};

struct FFlightProjectile
{
	EFlightShot Kind;
	FVector2D Pos, Velocity;
	float Damage, Life;
	bool bCritical = false;
	FFlightShotSpec Spec{};
	TArray<int32, TInlineAllocator<6>> HitIds;
};

struct FFlightSpark
{
	FVector2D Pos, Velocity;
	float Life, MaxLife;
	bool bFriendly;
};

struct FFlightImpact
{
	FVector2D Start, End;
	float Radius, Life; // Positive radius draws an expanding blast; zero draws an arc.
};

class FFlightRun
{
public:
	FThunderHUDState HUD;
	FFlightArmory Armory;
	FRandomStream Dice;
	FVector2D Player = {-370, 0};
	float Bank = 0, Invincible = 0, WaveTime = 0, FlightTime = 0;
	bool bFocus = false;
	bool bAutoMain = true, bOverheated = false, bLightFrame = false, bVectorEngine = false;
	bool bCoolingModule = false, bStabilityModule = false, bLockModule = false;
	int32 SkillIndex = 0, ArmorHits = 0, WeakHits = 0;
	float Heat = 0, SkillCooldown = 0, EvadeCooldown = 0, OverheatSeconds = 0;
	static constexpr float ShieldCapacity = 32.f, ShieldRechargePerNode = 12.f;
	float Shield = 0, ShieldDelay = 0, ShieldRechargeLeft = ShieldRechargePerNode;
	float GunCooldown[3] = {}, DodgeTime = 0, SlideTime = 0, DecoyTime = 0;
	float TurretHP[2] = {38.f, 38.f};
	float SlideSign = 1;
	bool bFireHeld[3] = {};
	void SetFireInput(bool bMainHeld, bool bLeftHeld, bool bRightHeld);
	void ActivateSkill();
	void Evade();
	void TickCombat(float Dt);
	void EquipShield(bool bEnabled, bool bAtLaunch);
	bool TrySortieWeapon(int32 Slot, bool bHasLock);
	float TurnMultiplier() const;
	float ResolveArmor(float Damage, EFlightFoe Kind, int32 Id, float Age, double Facing);
	void SerializeCombat(FArchive& Ar);
	TArray<FFlightEnemy> Enemies;
	TArray<FFlightProjectile> Shots;
	TArray<FFlightSpark> Sparks;
	TArray<FFlightImpact> Impacts;
	TArray<EFlightCue> Cues;

	bool bSortie = false, bSupportDisabled = false;
	EFlightNode SortieNode = EFlightNode::Patrol;
	int32 RouteStep = 0, PendingParts = 0, SettledParts = 0, ProtocolRerolls = 2;
	int32 BranchTaken[2] = {INDEX_NONE, INDEX_NONE};
	float ExtractionTime = 0.f;
	EArmWeapon RecoveredWeapon = EArmWeapon::None;
	int32 RecoveredSkill = INDEX_NONE;
	FString LastNodeReport;
	bool HasIslandCover() const { return bSortie && HUD.Sector == 1; }
	double CoverEntry(FVector2D Start, FVector2D End) const;

	void Reset(int32 Seed);
	void Launch(EThunderFlightMode Mode = EThunderFlightMode::Classic);
	void LaunchSortie(EThunderFlightMode Mode, int32 Sector);
	void ChooseRoute(int32 Index);
	void ReturnFromSortie(bool bSafe);
	void TickExtraction(float Dt, bool bHeld, bool bClear);
	bool RerollProtocols();
	void SerializeSortie(FArchive& Ar);
	static const TCHAR* SectorTitle(int32 Sector);
	void Step(float Dt, FVector2D Movement, bool bPrecision);
	void SelectUpgrade(int32 Index);
	void TickCampaign(float Dt, int32 ActiveEnemies, TFunctionRef<void(EFlightFoe, float, bool)> Spawn);
	void AwardKill(EFlightFoe Kind, bool bElite = false);
	void TakeHit(float Damage);
	void RecordCritical(float Damage);
	float EnemyHealth(EFlightFoe Kind, bool bElite) const;

private:
	enum class EFormation : uint8 { Column, Pincer, Sweep, Intercept };
	EFormation Formation = EFormation::Column;
	int32 NextId = 1, GroupsSent = 0, TargetGroups = 0;
	bool bBossSpawned = false;
	float SpawnIn = 0, WeaponTimers[3] = {};
	// Branch order and the salvage weapon are rolled at departure, including unvisited nodes.
	bool bSwapSupply = false, bSwapThreat = false, bObjectiveDown = false, bNodeProtocol = false;
	bool bBonusProtocol = false;
	EArmWeapon SalvageWeapon = EArmWeapon::Plasma;
	int32 EscortsDispatched = 0;

	void BeginNode(EFlightNode Node, int32 Step);
	void OpenRouteChoice(bool bThreat);
	void FinishCombatNode();
	void AdvanceAfterProtocol();
	void OfferProtocol(bool bNode);
	void TickSortie(int32 ActiveEnemies, TFunctionRef<void(EFlightFoe, float, bool)> Spawn);

	void BeginWave(int32 Sector, int32 Wave);
	void SpawnEnemy(EFlightFoe Kind, float Lane, bool bElite);
	void UpdateEnemies(float Dt);
	void FireHostile(FFlightEnemy& Foe);
	void FireWeapon(int32 Slot);
	void UpdateShots(float Dt);
	void HitTarget(int32 Id, float Damage);
	void ResolveImpact(FFlightProjectile& Shot, FFlightEnemy& Target);
	void Explosion(FVector2D Pos, int32 Count, bool bFriendly);
};
