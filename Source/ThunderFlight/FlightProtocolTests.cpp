#include "FlightArmory.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
constexpr auto ProtocolFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

bool PickProtocol(FFlightArmory& Armory, FRandomStream& Random, EFlightProtocol Wanted)
{
	for (int32 Try = 0; Try < 256; ++Try)
	{
		Armory.RollProtocols(Random, 1);
		const int32 Index = Armory.Rewards.IndexOfByPredicate([Wanted](const auto& Card) { return Card.Protocol == Wanted; });
		if (Index != INDEX_NONE) return Armory.ApplyReward(Index);
	}
	return false;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightProtocolPoolTest, "ThunderFlight.Sortie.ProtocolPool", ProtocolFlags)
bool FFlightProtocolPoolTest::RunTest(const FString& Parameters)
{
	FFlightArmory Armory;
	Armory.Slots[1] = {EArmWeapon::Arc, 2};
	Armory.Slots[2] = {EArmWeapon::Plasma, 1};
	Armory.ConfigureSortie(EArmAffix::Flux);
	Armory.bShieldModule = true;
	TestEqual(TEXT("Only the active specialization starts with a layer"), Armory.BuildStacks(EArmAffix::Flux), 1);
	TestEqual(TEXT("An equipped non-specialization gives no free stacks"), Armory.BuildStacks(EArmAffix::Blast), 0);
	FRandomStream Random(3309);
	TSet<EFlightProtocol> Owned;
	for (int32 Round = 0; Round < int32(EFlightProtocol::Count); ++Round)
	{
		Armory.RollProtocols(Random, 1 + Round);
		TSet<EFlightProtocol> Offer;
		for (const auto& Card : Armory.Rewards)
		{
			TestTrue(TEXT("Every new card is available exactly once"), !Owned.Contains(Card.Protocol) && !Offer.Contains(Card.Protocol));
			Offer.Add(Card.Protocol);
		}
		if (!TestEqual(TEXT("All applicable choices fill the hand"), Offer.Num(), FMath::Min(3, int32(EFlightProtocol::Count) - Round))) return false;
		if (Round == 4) TestTrue(TEXT("Fifth decision offers the chosen school"), Armory.Rewards.ContainsByPredicate([](const auto& Card){ return Card.Affix == EArmAffix::Flux; }));
		Owned.Add(Armory.Rewards.Last().Protocol);
		TestTrue(TEXT("Selected protocol applies"), Armory.ApplyReward(Armory.Rewards.Num() - 1));
	}
	TestEqual(TEXT("Specialization caps at four"), Armory.BuildStacks(EArmAffix::Flux), 4);
	TestEqual(TEXT("Universal protocols do not count as a school"), Armory.BuildStacks(EArmAffix::Hull), 0);
	Armory.RollProtocols(Random, 18);
	TestTrue(TEXT("Exhausted pool never offers duplicate cards"), Armory.Rewards.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightProtocolResumeTest, "ThunderFlight.Sortie.WeaponContinuity", ProtocolFlags)
bool FFlightProtocolResumeTest::RunTest(const FString& Parameters)
{
	FRandomStream Random(111);
	FFlightArmory Armory;
	Armory.Slots[0] = {EArmWeapon::Fan, 2};
	Armory.ConfigureSortie(EArmAffix::Blast);
	if (!TestTrue(TEXT("Slip protocol is attainable"), PickProtocol(Armory, Random, EFlightProtocol::SlipSight))) return false;
	Armory.RollEquipment(Random, 1);
	int32 Index = Armory.Rewards.IndexOfByPredicate([](const auto& Card){ return Card.Relic == EArmRelic::Echo; });
	if (!TestTrue(TEXT("Select echo before combat"), Armory.ApplyReward(Index))) return false;
	Armory.RollEquipment(Random, 1);
	TestEqual(TEXT("An equipped relic is absent from later offers"), Armory.Rewards.Num(), 2);
	TArray<FFlightShotSpec> Shots;
	for (int32 I = 0; I < 3; ++I) Armory.MakeVolley(0, Random, Shots);
	Armory.NotifyDodge();
	const FFlightGunSlot Other[] = {{EArmWeapon::Pulse, 1}, {}, {}};
	const FFlightGunSlot Original[] = {{EArmWeapon::Fan, 2}, {}, {}};
	Armory.RefitSortie(Other, EArmAffix::Precision, true);
	TestEqual(TEXT("Refit applies the selected airframe"), Armory.Stats.MaxHP, 80.f);
	Armory.RefitSortie(Original, EArmAffix::Blast, false);
	Armory.RollProtocols(Random, 3);
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	Armory.Serialize(Writer);
	FFlightArmory Loaded;
	FMemoryReader Reader(Bytes);
	Loaded.Serialize(Reader);
	TestTrue(TEXT("Complete armory checkpoint reads successfully"), !Reader.IsError() && Reader.AtEnd());
	if (!TestEqual(TEXT("The offered hand survives checkpointing"), Loaded.Rewards.Num(), Armory.Rewards.Num())) return false;
	for (int32 I = 0; I < Loaded.Rewards.Num(); ++I)
		TestTrue(TEXT("Unchosen cards keep their identity and displayed text"), Loaded.Rewards[I].Protocol == Armory.Rewards[I].Protocol &&
			Loaded.Rewards[I].Description == Armory.Rewards[I].Description);
	Shots.Reset();
	Loaded.MakeVolley(0, Random, Shots);
	if (!TestEqual(TEXT("Re-equipping and loading retain the fourth-volley echo"), Shots.Num(), 6)) return false;
	TestTrue(TEXT("Banked dodge narrows the fan and increases projectile speed"), Shots[0].Yaw == -9.f && Shots[0].Speed > 1200.f);
	TestTrue(TEXT("Echoes never trigger more impacts or count as new volleys"), Shots[0].VolleyId != 0 && Shots[3].VolleyId == 0 &&
		Shots[3].SplashRadius == 0 && Shots[3].Chain == 0);
	Loaded.ConfigureSortie(EArmAffix::Blast);
	TestFalse(TEXT("A new launch clears temporary protocols"), Loaded.HasProtocol(EFlightProtocol::SlipSight));
	TestEqual(TEXT("A new launch clears temporary relics"), Loaded.RelicRank(EArmRelic::Echo), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightProtocolTriggerTest, "ThunderFlight.Sortie.ProtocolTriggers", ProtocolFlags)
bool FFlightProtocolTriggerTest::RunTest(const FString& Parameters)
{
	FRandomStream Random(2114);
	FFlightArmory Armory;
	Armory.Slots[0] = {EArmWeapon::Fan, 1};
	Armory.Slots[1] = {EArmWeapon::Plasma, 1};
	Armory.Slots[2] = {EArmWeapon::Arc, 1};
	Armory.ConfigureSortie(EArmAffix::Blast);
	for (auto P : {EFlightProtocol::Weakpoint, EFlightProtocol::Cluster, EFlightProtocol::ChainReturn, EFlightProtocol::HeatSalvage})
		if (!TestTrue(TEXT("Scenario protocols are available with their compatible loadout"), PickProtocol(Armory, Random, P))) return false;
	Armory.Stats.CritChance = 0;
	float FireIn = 1.f;
	auto HitCore = [&]()
	{
		TArray<FFlightShotSpec> Shots;
		Armory.MakeVolley(0, Random, Shots);
		for (auto& Shot : Shots) Armory.DirectHit(Shot, Shot.Damage, 330.f, 42, true, false, true, FireIn);
		return Shots[0].bCritical;
	};
	TestFalse(TEXT("Opening fan impacts count as one volley"), HitCore());
	TestFalse(TEXT("Second fan still deals ordinary hits"), HitCore());
	TestTrue(TEXT("Two distinct core volleys prime a critical volley"), HitCore());
	TestFalse(TEXT("Window is consumed once"), HitCore());
	TArray<FFlightShotSpec> Bombs;
	Armory.MakeVolley(1, Random, Bombs);
	if (!TestEqual(TEXT("Cluster changes plasma into three smaller shots"), Bombs.Num(), 3)) return false;
	TestTrue(TEXT("Cluster trades shot damage and radius for spread"), Bombs[1].Yaw < 0 && Bombs[2].Yaw > 0 &&
		Bombs[0].SplashRadius < 155.f && Bombs[0].Damage < Armory.Stats.Attack * 3.f);
	float Heat = 60.f, Cooldown = 2.f;
	Armory.OnDirectKill(Bombs[0], 560, 1.f, Heat);
	TestEqual(TEXT("Distant kill cannot vent heat"), Heat, 60.f);
	Armory.OnDirectKill(Bombs[0], 80, 1.f, Heat);
	Armory.OnDirectKill(Bombs[1], 80, 1.f, Heat);
	TestEqual(TEXT("Only one close kill rebate in the cooldown window"), Heat, 48.f);
	Armory.OnChainEnd(Bombs[0], 0, 1.f, Cooldown);
	TestEqual(TEXT("Failed chains grant no cooldown"), Cooldown, 2.f);
	Armory.OnChainEnd(Bombs[0], 1, 1.f, Cooldown);
	Armory.OnChainEnd(Bombs[1], 2, 1.f, Cooldown);
	TestTrue(TEXT("Multiple hops and scatter have a bounded rebate"), FMath::IsNearlyEqual(Cooldown, 1.2f));
	return true;
}
#endif
