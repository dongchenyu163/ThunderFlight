#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "ThunderHUD.generated.h"

enum class EThunderHUDPhase : uint8 { Briefing, Flying, Upgrade, Victory, Defeat, Loadout, Paused, Route, Service, Returned };
enum class EThunderFlightMode : uint8 { Classic, FreeFlight };

struct FThunderHUDWeapon
{
	FString Name;
	int32 Rank = 0;
};

struct FThunderHUDChoice
{
	FString Name;
	FString Description;
	FString Rarity;
	FString BuildTag;
};

struct FThunderHUDItem
{
	FString Name;
	FString Effect;
};

struct FThunderHUDState
{
	EThunderHUDPhase Phase = EThunderHUDPhase::Briefing;
	EThunderFlightMode Mode = EThunderFlightMode::Classic;
	int32 Sector = 1;
	int32 SectorCount = 1;
	FString SectorName;
	FString EncounterName;
	FString BossName;
	int32 WaveCount = 3;
	float HP = 100.f;
	float MaxHP = 100.f;
	int32 XP = 0;
	int32 NextXP = 10;
	int32 Level = 1;
	int32 Score = 0;
	int32 Kills = 0;
	int32 Combo = 0;
	int32 BestCombo = 0;
	int32 LastCritDamage = 0;
	float ComboTime = 0.f;
	float CritTime = 0.f;
	int32 Wave = 1;
	float BossHP = 0.f;
	float BossMaxHP = 0.f;
	float Attack = 0.f;
	float FireRate = 0.f; // Shots per second
	float CritChance = 0.f; // 0..1
	float Armor = 0.f;
	TArray<FThunderHUDWeapon> Weapons; // Up to three, Rank == 0 means empty
	TArray<FThunderHUDChoice> Choices; // Keyboard order
	TArray<FThunderHUDItem> Equipment;
	TArray<FThunderHUDItem> Affixes;
	TArray<FThunderHUDItem> Synergies;
	FVector2D AimUV = FVector2D(-1, -1); // Gun line in normalized player viewport coordinates
	bool bHasTarget = false;
	FVector2D TargetUV = FVector2D::ZeroVector; // May extend beyond the screen edges
	float TargetRange = 0.f; // Meters
	float AirSpeed = 0.f; // Meters per second
	float Altitude = 0.f; // Meters
	FString ManeuverHint;
	bool bSortie = false, bEditing = false, bSuspended = false, bValidFit = true, bAutoMain = true, bOverheated = false;
	int32 BankedParts = 0, PendingParts = 0, SettledParts = 0, Unlocked = 1, FitRow = 0, Rerolls = 2;
	int32 Weight = 0, Power = 0, WeightLimit = 100, PowerLimit = 100, ArmorHits = 0, WeakHits = 0;
	int32 BranchTaken[2] = {INDEX_NONE, INDEX_NONE};
	int32 WeightChange = 0, PowerChange = 0;
	float Heat = 0, SkillCooldown = 0, EvadeCooldown = 0, OverheatSeconds = 0, GunCooldown[3] = {};
	float Shield = 0, MaxShield = 0;
	FString FrameName, SkillName, SchoolName, Status, FitHelp, Support, NodeReport, LootReport;
	FString FirePreview, HeatPreview;
	TArray<FThunderHUDItem> FitRows;
};

UCLASS()
class THUNDERFLIGHT_API AThunderHUD : public AHUD
{
	GENERATED_BODY()

public:
	AThunderHUD();
	FThunderHUDState State;
	virtual void DrawHUD() override;

private:
	UPROPERTY()
	TObjectPtr<UFont> DisplayFont;

	UPROPERTY()
	TObjectPtr<UFont> BodyFont;
};
