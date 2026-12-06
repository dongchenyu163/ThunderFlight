#include "FlightArmory.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ThunderHUD.h"

namespace
{
constexpr EAutomationTestFlags ArmoryFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

// Reroll the same level to exercise a specific public reward, leaving the
// equipment, volley counters and affixes untouched between offers.
template <typename PredicateType>
bool TakeOffer(FFlightArmory& Armory, FRandomStream& Dice, PredicateType Matches)
{
	for (int32 I = 0; I < 256; ++I)
	{
		Armory.RollRewards(Dice, 4);
		const int32 Index = Armory.Rewards.IndexOfByPredicate(Matches);
		if (Index != INDEX_NONE) return Armory.ApplyReward(Index);
	}
	return false;
}

bool TakeAffix(FFlightArmory& Armory, FRandomStream& Dice, EArmAffix Kind)
{
	return TakeOffer(Armory, Dice, [Kind](const FFlightArmReward& Card)
	{
		return Card.Type == EArmReward::Affix && Card.Affix == Kind;
	});
}

bool TakeRelic(FFlightArmory& Armory, FRandomStream& Dice, EArmRelic Kind)
{
	Armory.RollEquipment(Dice, 1);
	return Armory.ApplyReward(Armory.Rewards.IndexOfByPredicate([Kind](const FFlightArmReward& Card)
	{
		return Card.Type == EArmReward::Relic && Card.Relic == Kind;
	}));
}

TArray<FFlightShotSpec> Volley(FFlightArmory& Armory, FRandomStream& Dice, int32 Slot = 0)
{
	TArray<FFlightShotSpec> Result;
	Armory.MakeVolley(Slot, Dice, Result);
	return Result;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightWeaponsTest, "ThunderFlight.Armory.WeaponPatterns", ArmoryFlags)

bool FFlightWeaponsTest::RunTest(const FString& Parameters)
{
	FRandomStream Dice(3344);
	for (const EArmWeapon Kind : {EArmWeapon::Pulse, EArmWeapon::Fan, EArmWeapon::Seeker,
		EArmWeapon::Lance, EArmWeapon::Arc, EArmWeapon::Plasma})
	{
		FFlightArmory Armory;
		int32 Slot = 0;
		if (Kind != EArmWeapon::Pulse)
		{
			const bool bInstalled = TakeOffer(Armory, Dice, [Kind](const FFlightArmReward& Card)
			{
				return Card.Type == EArmReward::Install && Card.Weapon == Kind;
			});
			if (!TestTrue(TEXT("Every secondary can be installed through the reward screen"), bInstalled)) return false;
			Slot = 1;
		}
		Armory.Stats.CritChance = 0.f;
		const auto Shots = Volley(Armory, Dice, Slot);
		if (!TestTrue(TEXT("Weapons emit finite, positive payloads"), !Shots.IsEmpty()
			&& Shots[0].Kind == Kind && Shots[0].Damage > 0 && Shots[0].Speed > 0 && Armory.Cooldown(Slot) > 0)) return false;
		const FFlightShotSpec& First = Shots[0];
		bool bPattern = false;
		switch (Kind)
		{
		case EArmWeapon::Pulse:
			bPattern = Shots.Num() == 2 && First.Offset < 0 && Shots[1].Offset > 0 && Shots[1].Yaw == 0 && First.Yaw == 0;
			break;
		case EArmWeapon::Fan:
			bPattern = Shots.Num() == 3 && First.Yaw < -10 && Shots[1].Yaw == 0 && Shots[2].Yaw > 10;
			break;
		case EArmWeapon::Seeker:
			bPattern = Shots.Num() == 1 && First.TurnRate >= 180 && Volley(Armory, Dice, Slot)[0].Offset == -First.Offset;
			break;
		case EArmWeapon::Lance: bPattern = First.Pierce == 2 && First.Speed > 1250; break;
		case EArmWeapon::Arc: bPattern = Shots.Num() == 2 && First.Yaw < -30 && Shots[1].Yaw > 30 && First.Chain > 0 && First.ChainRange > 0; break;
		case EArmWeapon::Plasma: bPattern = First.SplashRadius >= 100 && First.SplashScale > .5f && First.Speed < 750; break;
		default: break;
		}
		TestTrue(FString::Printf(TEXT("%s has its own attack"), FFlightArmory::WeaponName(Kind)), bPattern);
	}
	FFlightArmory Empty;
	TestTrue(TEXT("Empty mounts emit nothing"), Volley(Empty, Dice, 2).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightArmoryRewardsTest, "ThunderFlight.Armory.RewardsAndBranches", ArmoryFlags)

bool FFlightArmoryRewardsTest::RunTest(const FString& Parameters)
{
	FRandomStream Dice(4503), ReplayDice(4503);
	FFlightArmory Armory, Replay;
	TSet<int32> Tiers;
	for (int32 I = 0; I < 96; ++I)
	{
		Armory.RollRewards(Dice, 5);
		Replay.RollRewards(ReplayDice, 5);
		if (!TestEqual(TEXT("Exactly three cards"), Armory.Rewards.Num(), 3)) return false;
		TestTrue(TEXT("Specialization milestone offers one upgrade for every offensive school"),
			Armory.Rewards[0].Affix == EArmAffix::Precision && Armory.Rewards[1].Affix == EArmAffix::Blast && Armory.Rewards[2].Affix == EArmAffix::Flux);
		for (int32 J = 0; J < 3; ++J)
		{
			const auto& Card = Armory.Rewards[J];
			TestTrue(TEXT("Offers replay from their seed"), Card.Name == Replay.Rewards[J].Name && Card.Description == Replay.Rewards[J].Description);
			if (Card.Type == EArmReward::Affix) Tiers.Add(Card.Tier);
		}
	}
	TestEqual(TEXT("All three affix qualities are obtainable"), Tiers.Num(), 3);
	TestFalse(TEXT("An invalid card is rejected"), Armory.ApplyReward(-1));
	TestEqual(TEXT("Refusing a card preserves the offer"), Armory.Rewards.Num(), 3);
	auto Install = [](const FFlightArmReward& Card) { return Card.Type == EArmReward::Install; };
	if (!TestTrue(TEXT("Two empty mounts can be filled"), TakeOffer(Armory, Dice, Install) && TakeOffer(Armory, Dice, Install))) return false;
	Armory.RollRewards(Dice, 4);
	const int32 Swap = Armory.Rewards.IndexOfByPredicate(Install);
	if (!TestTrue(TEXT("Full mounts permit replacing a secondary"), Swap != INDEX_NONE)) return false;
	const FFlightArmReward Replacement = Armory.Rewards[Swap];
	const auto OldKind = Armory.Slots[Replacement.Slot].Kind;
	TestTrue(TEXT("Replacement card names the item that will be lost"), Replacement.Description.Contains(FFlightArmory::WeaponName(OldKind)));
	Armory.ApplyReward(Swap);
	TestTrue(TEXT("Only the selected secondary is replaced at rank one"), Armory.Slots[Replacement.Slot].Kind == Replacement.Weapon
		&& Armory.Slots[Replacement.Slot].Rank == 1 && OldKind != Replacement.Weapon && Armory.Slots[0].Kind == EArmWeapon::Pulse);

	Armory.Reset();
	if (!TestTrue(TEXT("Can refit the starter"), TakeOffer(Armory, Dice, [](const FFlightArmReward& Card) { return Card.Type == EArmReward::RankUp; }))) return false;
	Armory.RollRewards(Dice, 3);
	FFlightArmory Wide = Armory;
	const int32 Focus = Armory.Rewards.IndexOfByPredicate([](const FFlightArmReward& Card) { return Card.Path == EArmPath::Focus; });
	const int32 Array = Wide.Rewards.IndexOfByPredicate([](const FFlightArmReward& Card) { return Card.Path == EArmPath::Array; });
	if (!TestTrue(TEXT("Both branches are offered for the same mount"), Armory.ApplyReward(Focus) && Wide.ApplyReward(Array))) return false;
	Armory.Stats.CritChance = Wide.Stats.CritChance = 0;
	const auto Focused = Volley(Armory, Dice);
	const auto Spread = Volley(Wide, Dice);
	TestTrue(TEXT("Focus trades coverage for penetration and per-shot damage"), Focused.Num() == 2 && Focused[0].Pierce > 0);
	TestTrue(TEXT("Array adds flanking shots at a per-shot cost"), Spread.Num() == 4 && Spread.Last().Yaw > 0 && Spread[0].Damage < Focused[0].Damage);
	const auto HighRank = [](const FFlightArmReward& Card) { return Card.Type == EArmReward::RankUp && Card.Slot == 0; };
	TestTrue(TEXT("Later ranks retain the branch"), TakeOffer(Wide, Dice, HighRank) && TakeOffer(Wide, Dice, HighRank)
		&& Wide.Slots[0].Rank == FFlightArmory::MaxRank && Wide.Slots[0].Path == EArmPath::Array);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightArmoryBuildsTest, "ThunderFlight.Armory.SynergyThresholds", ArmoryFlags)

bool FFlightArmoryBuildsTest::RunTest(const FString& Parameters)
{
	FRandomStream Dice(382);
	for (const EArmAffix School : {EArmAffix::Precision, EArmAffix::Blast, EArmAffix::Flux})
	{
		FFlightArmory Armory;
		for (int32 Target = 1; Target <= 4; ++Target)
		{
			while (Armory.BuildStacks(School) < Target)
			{
				if (!TestTrue(TEXT("A matching affix increments its school"), TakeAffix(Armory, Dice, School))) return false;
			}
			// Copies share the actual equipped gear and affixes, with a fresh counter.
			FFlightArmory Probe = Armory;
			Probe.Stats.CritChance = 1.f;
			const auto First = Volley(Probe, Dice);
			const auto Second = Volley(Probe, Dice);
			const auto Third = Volley(Probe, Dice);
			if (School == EArmAffix::Precision)
			{
				TestEqual(TEXT("Critical shots pierce starting at two stacks"), First[0].Pierce, Target >= 2 ? 1 : 0);
				TestTrue(TEXT("Four stacks multiply critical hits by 2.6"), FMath::IsNearlyEqual(First[0].Damage, Probe.Stats.Attack * (Target == 4 ? 2.6f : 2.f)));
			}
			else if (School == EArmAffix::Blast)
			{
				TestEqual(TEXT("Blast radius progresses from zero through both thresholds"), First[0].SplashRadius, Target == 4 ? 112.f : Target >= 2 ? 80.f : 0.f);
				if (Target == 4) TestEqual(TEXT("Fourth stack increases splash damage"), First[0].SplashScale, .65f);
			}
			else
			{
				TestEqual(TEXT("Flux is periodic and does not fire on the opening volley"), First[0].Chain, 0);
				TestEqual(TEXT("Second volley chains at four stacks"), Second[0].Chain, Target == 4 ? 1 : 0);
				TestEqual(TEXT("Third volley chains at two or three stacks"), Third[0].Chain, Target == 2 || Target == 3 ? 1 : 0);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightArmoryRelicsTest, "ThunderFlight.Armory.BossRelics", ArmoryFlags)

bool FFlightArmoryRelicsTest::RunTest(const FString& Parameters)
{
	FRandomStream Dice(212);
	FFlightArmory Echo, Relay, Chamber;
	if (!TestTrue(TEXT("Boss rewards offer all three modules"), TakeRelic(Echo, Dice, EArmRelic::Echo)
		&& TakeRelic(Relay, Dice, EArmRelic::Relay) && TakeRelic(Chamber, Dice, EArmRelic::Chamber))) return false;
	TestTrue(TEXT("Echo lowers firing rate"), Echo.Cooldown(0) > FFlightArmory().Cooldown(0));
	for (int32 I = 1; I <= 4; ++I)
	{
		TestEqual(TEXT("Echo adds a duplicate volley on its fourth trigger"), Volley(Echo, Dice).Num(), I == 4 ? 4 : 2);
	}
	TestTrue(TEXT("Relay trades direct damage for chains"), Relay.Stats.Attack < 9.f && Volley(Relay, Dice)[0].Chain == 1);
	const float RelayAttack = Relay.Stats.Attack;
	TakeRelic(Relay, Dice, EArmRelic::Relay);
	TestTrue(TEXT("Upgrading a relic improves the effect while charging its penalty once"), Relay.Stats.Attack == RelayAttack && Volley(Relay, Dice)[0].Chain == 2);
	const auto Shot = Volley(Chamber, Dice)[0];
	TestTrue(TEXT("Chamber attaches splash to the starter at a speed cost"), Shot.SplashRadius >= 95.f && Shot.Speed < 1250.f);

	FThunderHUDState HUD;
	HUD.HP = 23;
	HUD.Level = 8;
	if (!TestTrue(TEXT("Life and armor affixes stack"), TakeAffix(Relay, Dice, EArmAffix::Hull) && TakeAffix(Relay, Dice, EArmAffix::Hull))) return false;
	Relay.FillHUD(HUD);
	TestTrue(TEXT("HUD retains run state and exposes all mounts, relics and synergies"),
		HUD.HP == 23 && HUD.Level == 8 && HUD.Weapons.Num() == 3 && HUD.Equipment.Num() == 1 && HUD.Synergies.Num() == 3);
	TestTrue(TEXT("Only owned affixes appear, grouped by count and effective stats"), HUD.Affixes.Num() == 1
		&& HUD.Affixes[0].Name.EndsWith(TEXT("×2"))
		&& HUD.Affixes[0].Effect.Contains(FString::Printf(TEXT("+%.0f"), HUD.MaxHP - 100.f))
		&& HUD.Affixes[0].Effect.Contains(FString::Printf(TEXT("+%.2f"), HUD.Armor)));
	Relay.Reset();
	Relay.FillHUD(HUD);
	TestTrue(TEXT("Restart clears relics and affixes and restores the starter stats"), HUD.Equipment.IsEmpty()
		&& HUD.Affixes.IsEmpty() && HUD.Attack == 9.f && HUD.Weapons[1].Rank == 0);
	return true;
}
#endif
