#include "FlightRun.h"
#include "Serialization/Archive.h"

namespace
{
constexpr float SalvageDeadline = 30.f;
constexpr float TransportDeadline = 24.f;

const TCHAR* NodeName(EFlightNode Node)
{
	switch (Node)
	{
	case EFlightNode::Patrol: return TEXT("外围巡逻");
	case EFlightNode::Salvage: return TEXT("残骸打捞");
	case EFlightNode::Transport: return TEXT("运输截击");
	case EFlightNode::Service: return TEXT("前线整备");
	case EFlightNode::Relay: return TEXT("雷达阵列");
	case EFlightNode::Elite: return TEXT("重装精英");
	default: return TEXT("旗舰会战");
	}
}
}

void FFlightRun::BeginNode(EFlightNode Node, int32 Step)
{
	SortieNode = Node;
	ExtractionTime = 0.f;
	ShieldRechargeLeft = ShieldRechargePerNode;
	HUD.Wave = RouteStep = Step;
	WaveTime = 0.f;
	SpawnIn = .8f;
	GroupsSent = 0;
	TargetGroups = Node == EFlightNode::Patrol ? 5 : Node == EFlightNode::Elite ? 4 : 3;
	bBossSpawned = bObjectiveDown = bNodeProtocol = bBonusProtocol = false;
	EscortsDispatched = 0;
	Formation = static_cast<EFormation>(Dice.RandRange(0, 3));
	Enemies.Reset();
	Shots.Reset();
	Sparks.Reset();
	Impacts.Reset();
	HUD.ComboTime = 0.f;
	HUD.Combo = 0;
	HUD.BossHP = HUD.BossMaxHP = 0.f;
	HUD.Phase = EThunderHUDPhase::Flying;
	HUD.Choices.Reset();
	HUD.EncounterName = NodeName(Node);
	if (Node == EFlightNode::Service)
	{
		HUD.HP = FMath::Min(HUD.MaxHP, HUD.HP + HUD.MaxHP * .2f);
		Armory.RollEquipment(Dice, HUD.Sector);
		Armory.FillHUD(HUD);
		HUD.Phase = EThunderHUDPhase::Service;
		Cues.AddUnique(EFlightCue::Upgrade);
	}
	else if (Node == EFlightNode::Elite) HUD.EncounterName = TEXT("击破金翼精英及其护航");
	else if (Node == EFlightNode::Relay) HUD.EncounterName = TEXT("摧毁信标塔，切断增援");
	else if (Node == EFlightNode::Flagship)
		HUD.EncounterName = bSupportDisabled ? TEXT("雷达已毁 · 锁定与增援关闭") : TEXT("雷达在线 · 锁定与护航待命");
}

void FFlightRun::OpenRouteChoice(bool bThreat)
{
	HUD.Phase = EThunderHUDPhase::Route;
	HUD.EncounterName = bThreat ? TEXT("旗舰前哨") : TEXT("补给航线");
	HUD.Choices.Reset(2);
	if (bThreat)
	{
		HUD.Choices.Add({NodeName(EFlightNode::Relay), TEXT("击毁信标塔，取消旗舰的锁定齐射与两批护航。清除设施即可脱离。"),
			TEXT("设施破坏"), TEXT("切断旗舰增援")});
		HUD.Choices.Add({NodeName(EFlightNode::Elite), TEXT("击破金翼精英，取得侧翼电弧、诱饵技能与额外协议。旗舰雷达保持在线。"),
			TEXT("高威胁"), TEXT("永久武器与技能")});
	}
	else
	{
		HUD.Choices.Add({NodeName(EFlightNode::Salvage), FString::Printf(TEXT("30 秒内击破残骸货箱，回收%s。错过仍可进入整备点。"),
			FFlightArmory::WeaponName(SalvageWeapon)), TEXT("打捞目标"), TEXT("永久武器")});
		HUD.Choices.Add({NodeName(EFlightNode::Transport), TEXT("24 秒内截获运输货舱，额外取得 18 零件并修复 15% 耐久。错过仍可整备。"),
			TEXT("限时截击"), TEXT("零件与修复")});
	}
	if (Armory.HasProtocol(EFlightProtocol::Recon))
	{
		HUD.Choices[0].Description += bThreat ? TEXT(" 侦察：信标固定，护航最多三批。") : TEXT(" 侦察：金色货箱固定，优先瞄准箱体。");
		HUD.Choices[1].Description += bThreat ? TEXT(" 侦察：旗舰增援在交战后第 12、28 秒到场。") : TEXT(" 侦察：货舱移动，护航最多三批。");
	}
	if (bThreat ? bSwapThreat : bSwapSupply) HUD.Choices.Swap(0, 1);
}

void FFlightRun::ChooseRoute(int32 Index)
{
	if (!bSortie || HUD.Phase != EThunderHUDPhase::Route || !HUD.Choices.IsValidIndex(Index)) return;
	if (RouteStep == 1)
	{
		BranchTaken[0] = Index;
		BeginNode((Index == 0) != bSwapSupply ? EFlightNode::Salvage : EFlightNode::Transport, 2);
	}
	else if (RouteStep == 3)
	{
		BranchTaken[1] = Index;
		BeginNode((Index == 0) != bSwapThreat ? EFlightNode::Relay : EFlightNode::Elite, 4);
	}
}

void FFlightRun::OfferProtocol(bool bNode)
{
	bNodeProtocol = bNode;
	++HUD.Level;
	Armory.RollProtocols(Dice, HUD.Level);
	Armory.FillHUD(HUD);
	HUD.Phase = EThunderHUDPhase::Upgrade;
	Cues.AddUnique(EFlightCue::Upgrade);
}

bool FFlightRun::RerollProtocols()
{
	if (!bSortie || HUD.Phase != EThunderHUDPhase::Upgrade || ProtocolRerolls <= 0) return false;
	--ProtocolRerolls;
	Armory.RollProtocols(Dice, HUD.Level);
	Armory.FillHUD(HUD);
	return true;
}

void FFlightRun::AdvanceAfterProtocol()
{
	bNodeProtocol = false;
	if (bBonusProtocol)
	{
		bBonusProtocol = false;
		OfferProtocol(true);
	}
	else if (RouteStep == 1) OpenRouteChoice(false);
	else if (RouteStep == 2) BeginNode(EFlightNode::Service, 3);
	else if (RouteStep == 4) BeginNode(EFlightNode::Flagship, 5);
}

void FFlightRun::FinishCombatNode()
{
	const int32 Base = 5 + HUD.Sector * 2;
	PendingParts += Base;
	LastNodeReport = FString::Printf(TEXT("%s完成，取得 %d 零件。"), NodeName(SortieNode), Base);
	switch (SortieNode)
	{
	case EFlightNode::Salvage:
		if (bObjectiveDown)
			LastNodeReport = FString::Printf(TEXT("打捞成功，%s已入库。"), FFlightArmory::WeaponName(SalvageWeapon));
		else LastNodeReport = TEXT("打捞窗口关闭，未取得货箱。");
		break;
	case EFlightNode::Transport:
		if (bObjectiveDown)
		{
			PendingParts += 18;
			HUD.HP = FMath::Min(HUD.MaxHP, HUD.HP + .15f * HUD.MaxHP);
			LastNodeReport = TEXT("截击成功，额外回收 18 零件并修复 15% 耐久。");
		}
		else LastNodeReport = TEXT("运输货舱已脱离，未取得额外物资。");
		break;
	case EFlightNode::Relay:
		bSupportDisabled = true;
		LastNodeReport = TEXT("雷达阵列已毁，旗舰失去锁定齐射与两批增援。");
		break;
	case EFlightNode::Elite:
		bBonusProtocol = true;
		LastNodeReport = TEXT("击破金翼精英，缴获侧翼电弧与诱饵。");
		break;
	default: break;
	}
	HUD.EncounterName = LastNodeReport;
	OfferProtocol(true);
}

void FFlightRun::TickSortie(int32 ActiveEnemies, TFunctionRef<void(EFlightFoe, float, bool)> Spawn)
{
	if (SortieNode == EFlightNode::Flagship)
	{
		if (!bBossSpawned && SpawnIn <= 0.f)
		{
			bBossSpawned = true;
			Spawn(EFlightFoe::Commander, 0.f, false);
			HUD.BossHP = HUD.BossMaxHP = EnemyHealth(EFlightFoe::Commander, false);
		}
		if (!bSupportDisabled && EscortsDispatched < 2)
		{
			const float Arrival = 12.f + 16.f * EscortsDispatched;
			if (WaveTime >= Arrival)
			{
				Spawn(EFlightFoe::Gunship, EscortsDispatched ? 360.f : -360.f, false);
				Spawn(EFlightFoe::Scout, EscortsDispatched ? -280.f : 280.f, false);
				++EscortsDispatched;
				HUD.EncounterName = FString::Printf(TEXT("雷达在线 · 护航 %d/2 已到场"), EscortsDispatched);
			}
			else if (WaveTime >= Arrival - 3.f) HUD.EncounterName = TEXT("雷达锁定 · 护航即将抵达");
		}
		return;
	}

	const bool bPatrol = SortieNode == EFlightNode::Patrol;
	const float Deadline = SortieNode == EFlightNode::Salvage ? SalvageDeadline :
		SortieNode == EFlightNode::Transport ? TransportDeadline : 0.f;
	if (Deadline > 0.f)
		HUD.EncounterName = FString::Printf(TEXT("%s · 目标剩余 %d 秒"), NodeName(SortieNode), FMath::Max(0, FMath::CeilToInt(Deadline - WaveTime)));
	// Side contracts finish on the target, even with escorts still in play. Patrol stragglers may withdraw.
	if (bObjectiveDown || (Deadline > 0.f && WaveTime >= Deadline) ||
		(bPatrol && GroupsSent >= TargetGroups && (ActiveEnemies == 0 || SpawnIn <= -20.f)))
	{
		FinishCombatNode();
		return;
	}
	if (SpawnIn > 0.f || GroupsSent >= TargetGroups || ActiveEnemies >= 9) return;
	if (!bPatrol && GroupsSent == 0)
	{
		Spawn(EFlightFoe::Objective, Dice.FRandRange(-170.f, 170.f), SortieNode == EFlightNode::Elite);
	}
	const int32 Count = bPatrol && GroupsSent == 0 ? 1 : 2 + (GroupsSent + HUD.Sector) % 2;
	const float Center = GroupsSent == 0 ? 0.f : Dice.FRandRange(-350.f, 350.f);
	for (int32 I = 0; I < Count; ++I)
	{
		const float Lane = Center + (I - (Count - 1) * .5f) * 190.f;
		const bool bHeavy = (I + GroupsSent + HUD.Sector) % 4 == 0;
		Spawn(bHeavy ? EFlightFoe::Gunship : EFlightFoe::Scout, Lane, false);
	}
	++GroupsSent;
	SpawnIn = Dice.FRandRange(3.4f, 4.4f);
}

void FFlightRun::ReturnFromSortie(bool bSafe)
{
	if (!bSortie) return;
	const bool bExtracted = HUD.Phase == EThunderHUDPhase::Flying && ExtractionTime >= 2.5f;
	if (bSafe ? HUD.Phase != EThunderHUDPhase::Service : (HUD.Phase != EThunderHUDPhase::Paused && !bExtracted)) return;
	SettledParts = bSafe ? PendingParts : PendingParts / 2;
	HUD.Phase = EThunderHUDPhase::Returned;
	LastNodeReport = bSafe ? TEXT("在前线整备点安全返航，全额结算零件。") : TEXT("放弃本次出击，结算一半零件。");
	HUD.Choices.Reset();
}

void FFlightRun::TickExtraction(float Dt, bool bHeld, bool bClear)
{
	if (!bSortie || HUD.Phase != EThunderHUDPhase::Flying) { ExtractionTime = 0.f; return; }
	if (!bHeld || !bClear || Invincible > 0.f)
	{
		ExtractionTime = 0.f;
		if (bHeld) HUD.ManeuverHint = TEXT("撤退受阻 · 脱离近敌与弹幕");
		return;
	}
	ExtractionTime += Dt;
	HUD.ManeuverHint = FString::Printf(TEXT("紧急撤退 %.1f / 2.5 秒 · 结算一半零件"), ExtractionTime);
	if (ExtractionTime >= 2.5f) ReturnFromSortie(false);
}

void FFlightRun::SerializeSortie(FArchive& Ar)
{
	Ar << ExtractionTime;
	for (auto& Branch : BranchTaken) Ar << Branch;
	Ar << bSortie << bSupportDisabled << SortieNode << RouteStep << PendingParts << SettledParts << ProtocolRerolls;
	Ar << RecoveredWeapon << RecoveredSkill << LastNodeReport << bSwapSupply << bSwapThreat << bObjectiveDown;
	Ar << bNodeProtocol << bBonusProtocol << SalvageWeapon << EscortsDispatched;
	Ar << Formation << GroupsSent << TargetGroups << bBossSpawned << SpawnIn;
}
