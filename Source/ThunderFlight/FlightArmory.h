#pragma once

#include "CoreMinimal.h"

struct FThunderHUDState;

enum class EArmWeapon : uint8 { None, Pulse, Fan, Seeker, Lance, Arc, Plasma };
enum class EArmPath : uint8 { None, Focus, Array };
enum class EArmAffix : uint8 { Precision, Blast, Flux, Hull };
enum class EArmRelic : uint8 { Echo, Relay, Chamber };
enum class EArmReward : uint8 { Install, RankUp, Evolve, Affix, Relic, Protocol };
enum class EFlightProtocol : uint8
{
	Weakpoint, Refraction, SlipSight, LongFocus,
	BlastPulse, HeatSalvage, Cluster, Shrapnel,
	Mark, ChainReturn, Discharge, ShortCircuit,
	CoolingBypass, Recharge, Recon, LightFrame, Count
};

struct FFlightGunSlot
{
	EArmWeapon Kind = EArmWeapon::None;
	int32 Rank = 0;
	EArmPath Path = EArmPath::None;
};

struct FFlightArmStats
{
	float Attack = 9.f;
	float FireRate = 3.5f;
	float CritChance = .08f;
	float Armor = 0.f;
	float MaxHP = 100.f;
};

// Offset, Speed and both radii use the same spatial scale. Pitch/altitude and
// aiming are supplied by the mode. A hit may affect each target only once.
struct FFlightShotSpec
{
	EArmWeapon Kind = EArmWeapon::None;
	float Offset = 0.f;
	float Yaw = 0.f;
	float Speed = 0.f;
	float Damage = 0.f;
	float Life = 2.8f;
	bool bCritical = false;
	float TurnRate = 0.f;
	int32 Pierce = 0; // Extra direct hits after the first.
	int32 Chain = 0;  // Extra targets, each for Damage * ChainScale. No recursive effects.
	float ChainRange = 0.f;
	float ChainScale = .55f;
	float SplashRadius = 0.f;
	float SplashScale = .4f; // Excludes the primary target.
	uint32 VolleyId = 0; // Shared by direct projectiles from one sortie volley. Echoes have no ID.
};

struct FFlightArmReward
{
	FString Name, Description, Rarity, BuildTag;
	int32 Slot = INDEX_NONE;
	EArmReward Type = EArmReward::Affix;
	EArmWeapon Weapon = EArmWeapon::None;
	EArmPath Path = EArmPath::None;
	EArmAffix Affix = EArmAffix::Precision;
	EArmRelic Relic = EArmRelic::Echo;
	int32 Tier = 0;
	EFlightProtocol Protocol = EFlightProtocol::Weakpoint;
};

class FFlightArmory
{
public:
	static constexpr int32 SlotCount = 3;
	static constexpr int32 MaxRank = 5;
	FFlightGunSlot Slots[SlotCount] = {{EArmWeapon::Pulse, 1}, {}, {}};
	FFlightArmStats Stats;
	TArray<FFlightArmReward> Rewards;
	bool bShieldModule = false;

	void Reset();
	void ConfigureSortie(EArmAffix Specialization);
	void RefitSortie(const FFlightGunSlot* NewSlots, EArmAffix NewSchool, bool bLight);
	void RollProtocols(FRandomStream& Random, int32 Level);
	void Serialize(FArchive& Ar);
	bool HasProtocol(EFlightProtocol Protocol) const;
	void NotifyDodge();
	float DirectHit(FFlightShotSpec& Shot, float BaseDamage, float Distance, int32 TargetId,
		bool bExposed, bool bArmored, bool bBoss, float& TargetFireIn);
	bool IsMarked(int32 TargetId) const { return TargetId == MarkedId; }
	void OnDirectKill(const FFlightShotSpec& Shot, float Distance, float Time, float& Heat);
	void OnChainEnd(const FFlightShotSpec& Shot, int32 Hops, float Time, float& SkillCooldown);
	void RollRewards(FRandomStream& Random, int32 Level);
	void RollEquipment(FRandomStream& Random, int32 Sector);
	bool ApplyReward(int32 Index);
	float Cooldown(int32 Slot) const;
	// Appends to Out. Each equipped slot tracks its own volley count.
	void MakeVolley(int32 Slot, FRandomStream& Random, TArray<FFlightShotSpec>& Out);
	void FillHUD(FThunderHUDState& HUD) const;
	static const TCHAR* WeaponName(EArmWeapon Kind);
	FString SlotName(int32 Slot) const;
	int32 BuildStacks(EArmAffix School) const;
	int32 RelicRank(EArmRelic Relic) const;

private:
	int32 AffixCounts[4] = {};
	float AffixPower[4] = {};
	int32 Relics[3] = {};
	uint32 Volleys[SlotCount] = {};
	bool bSortie = false, bLightFrame = false;
	EArmAffix PrimarySchool = EArmAffix::Precision;
	uint32 ProtocolMask = 0, VolleySerial = 0;
	uint32 WeaponVolleys[7] = {};
	uint32 LastWeakVolley = 0, LastShortVolley = 0;
	int32 WeakHits = 0, ShortHits = 0, SlipVolleys = 0, MarkedId = INDEX_NONE;
	float NextHeatRefund = 0, NextSkillRefund = 0;
	bool SchoolEquipped(EArmAffix School) const;

	void UpdateStats();
	void OfferInstall(FRandomStream& Random, int32 Slot);
	void OfferRank(int32 Slot, EArmPath Path);
	void OfferAffix(FRandomStream& Random, EArmAffix Affix, int32 Level);
	void OfferRelic(EArmRelic Kind);
};
