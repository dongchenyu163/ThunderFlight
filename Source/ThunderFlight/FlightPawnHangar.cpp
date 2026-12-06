#include "FlightPawn.h"
#include "GameFramework/PlayerController.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

void AFlightPawn::ApplyFit(const FHangarLoadout& Fit, bool bAtLaunch)
{
	FFlightGunSlot Slots[3];
	Archive.Hangar.MakeSlots(Fit, Slots);
	const float HullFraction = Run.HUD.MaxHP > 0 ? Run.HUD.HP / Run.HUD.MaxHP : 1.f;
	if (bAtLaunch)
	{
		for (int32 I = 0; I < 3; ++I) Run.Armory.Slots[I] = Slots[I];
		Run.Armory.ConfigureSortie(Fit.School);
	}
	else
	{
		for (int32 I = 0; I < 3; ++I)
			if (Run.Armory.Slots[I].Kind != EArmWeapon::None)
				Sortie.StowedCooldown[static_cast<int32>(Run.Armory.Slots[I].Kind)] = Run.GunCooldown[I];
	}
	Run.Armory.RefitSortie(Slots, Fit.School, Fit.bLight);
	// Recomputing derived stats also rebuilds Choices. Retain the pending service reward hand.
	Run.Armory.FillHUD(Run.HUD);
	Run.HUD.HP = Run.HUD.MaxHP * (bAtLaunch ? 1.f : HullFraction);
	Run.bLightFrame = Fit.bLight; Run.bVectorEngine = Fit.bVector;
	Run.bCoolingModule = Fit.HasModule(1); Run.bStabilityModule = Fit.HasModule(2); Run.bLockModule = Fit.HasModule(3);
	Run.EquipShield(Fit.HasModule(4), bAtLaunch);
	Run.SkillIndex = Fit.Skill;
	for (int32 I = 0; I < 3; ++I) Run.GunCooldown[I] = Sortie.StowedCooldown[static_cast<int32>(Fit.Guns[I])];
	Sortie.Fit = Fit;
}

void AFlightPawn::OpenWorkshop()
{
	bEditing = true;
	Draft = Run.bSortie ? Sortie.Fit : Archive.Hangar.Fit;
	EditRow = 0;
	Notice.Reset();
	RefreshHUD(true);
}

void AFlightPawn::WorkshopInput(APlayerController& PC)
{
	auto Press = [&](FKey Key) { return PC.WasInputKeyJustPressed(Key); };
	auto& H = Archive.Hangar;
	if (Press(EKeys::BackSpace) || Press(EKeys::Escape)) { bEditing = false; Notice.Reset(); }
	else if (Press(EKeys::Up) || Press(EKeys::Down))
	{
		EditRow = (EditRow + (Press(EKeys::Up) ? H.RowCount - 1 : 1)) % H.RowCount;
		Notice.Reset();
	}
	else if (Press(EKeys::Left) || Press(EKeys::Right))
	{
		H.Cycle(Draft, EditRow, Press(EKeys::Left) ? -1 : 1);
		Notice.Reset();
	}
	else if (Press(EKeys::Enter))
	{
		Notice = H.Problem(Draft);
		if (Notice.IsEmpty())
		{
			if (Run.bSortie) ApplyFit(Draft, false);
			else H.Fit = Draft;
			bEditing = false;
			Notice = TEXT("配装已应用");
			Checkpoint();
		}
	}
	else if (!Run.bSortie && (Press(EKeys::U) || Press(EKeys::B) || Press(EKeys::F1) || Press(EKeys::F2) || Press(EKeys::F3)))
	{
		if (Press(EKeys::U) || Press(EKeys::B))
		{
			Notice = Press(EKeys::U) ? H.Improve(Draft, EditRow) : H.ToggleBranch(Draft, EditRow);
			Checkpoint();
		}
		const FKey Keys[] = {EKeys::F1, EKeys::F2, EKeys::F3};
		for (int32 I = 0; I < 3; ++I)
		{
			if (!Press(Keys[I])) continue;
			if (PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift))
			{
				Notice = H.Problem(Draft);
				if (!Notice.IsEmpty()) break;
				H.Presets[I] = Draft; H.HasPreset[I] = true;
				Notice = FString::Printf(TEXT("已存为配装 %d"), I + 1);
				Checkpoint();
			}
			else if (H.HasPreset[I]) { Draft = H.Presets[I]; Notice = FString::Printf(TEXT("已载入配装 %d，回车应用"), I + 1); }
			else Notice = TEXT("该配装位为空");
		}
	}
	else return;
	RefreshHUD(true);
}

void AFlightPawn::RefreshHUD(bool bFitChanged)
{
	auto& H = Run.HUD;
	const auto& Profile = Archive.Hangar;
	H.bSortie = Run.bSortie; H.bEditing = bEditing; H.bSuspended = !Archive.InFlight.IsEmpty();
	H.BankedParts = Profile.Parts; H.Unlocked = Profile.Unlocked;
	if (H.Phase == EThunderHUDPhase::Briefing)
	{
		H.Sector = Profile.Sector;
		H.SectorName = FFlightRun::SectorTitle(Profile.Sector);
	}
	if (bFitChanged && (bEditing || H.Phase == EThunderHUDPhase::Briefing))
		Profile.FillEditor(H, bEditing ? Draft : Profile.Fit, Run.bSortie ? Sortie.Fit : Profile.Fit,
			EditRow, Run.bSortie ? &Run.Armory : nullptr);
	H.Status = Notice;
	if (bEditing && H.Status.IsEmpty()) H.Status = Profile.Problem(Draft);
	if (!Run.bSortie) return;
	H.PendingParts = Run.PendingParts; H.SettledParts = Run.SettledParts; H.Rerolls = Run.ProtocolRerolls;
	H.BranchTaken[0] = Run.BranchTaken[0]; H.BranchTaken[1] = Run.BranchTaken[1];
	H.NodeReport = Run.LastNodeReport; H.LootReport = Sortie.NewItems;
	H.Support = Run.bSupportDisabled ? TEXT("雷达已拆除") : TEXT("雷达在线");
	H.Heat = Run.Heat; H.bOverheated = Run.bOverheated; H.bAutoMain = Run.bAutoMain;
	H.MaxShield = Run.Armory.bShieldModule ? FFlightRun::ShieldCapacity : 0.f;
	H.Shield = Run.Armory.bShieldModule ? Run.Shield : 0.f;
	H.SkillCooldown = Run.SkillCooldown; H.EvadeCooldown = Run.EvadeCooldown;
	H.ArmorHits = Run.ArmorHits; H.WeakHits = Run.WeakHits; H.OverheatSeconds = Run.OverheatSeconds;
	if (!bEditing) H.SkillName = Profile.SkillName(Run.SkillIndex);
	for (int32 I = 0; I < 3; ++I) H.GunCooldown[I] = Run.GunCooldown[I];
}

void AFlightPawn::ProcessAwards()
{
	if (!Run.bSortie || bAccounted) return;
	const bool bDrop = Run.RecoveredWeapon != EArmWeapon::None || Run.RecoveredSkill != INDEX_NONE;
	auto AddItem = [&](const FString& Item)
	{
		if (Item.IsEmpty()) return;
		if (!Sortie.NewItems.IsEmpty()) Sortie.NewItems += TEXT("、");
		Sortie.NewItems += Item;
	};
	AddItem(Archive.Hangar.RegisterWeapon(Run.RecoveredWeapon));
	AddItem(Archive.Hangar.RegisterSkill(Run.RecoveredSkill));
	Run.RecoveredWeapon = EArmWeapon::None;
	Run.RecoveredSkill = INDEX_NONE;
	const auto Phase = Run.HUD.Phase;
	if (Phase == EThunderHUDPhase::Victory || Phase == EThunderHUDPhase::Returned || Phase == EThunderHUDPhase::Defeat)
	{
		Archive.Hangar.Parts += Run.SettledParts;
		if (Phase == EThunderHUDPhase::Victory)
			Archive.Hangar.Unlocked = FMath::Max(Archive.Hangar.Unlocked, FMath::Min(4, Run.HUD.Sector + 1));
		bAccounted = true;
		Archive.InFlight.Reset();
	}
	if (bDrop || bAccounted) bNeedsSave = true;
}

bool AFlightPawn::Checkpoint()
{
	ProcessAwards();
	if (Run.bSortie && !bAccounted)
	{
		TArray<uint8> Bytes;
		FMemoryWriter W(Bytes);
		Sortie.Serialize(W, Run, FreeFlight);
		if (W.IsError()) { bNeedsSave = true; Notice = TEXT("写入出击快照失败"); return false; }
		Archive.InFlight = MoveTemp(Bytes);
	}
	bNeedsSave = !Archive.Commit();
	SinceSave = 0;
	if (bNeedsSave) Notice = TEXT("存档写入失败，请检查磁盘可用空间");
	return !bNeedsSave;
}

void AFlightPawn::ResumeSortie()
{
	FFlightSaveReader R(Archive.InFlight);
	Sortie.Serialize(R, Run, FreeFlight, [this](EThunderFlightMode M, int32 Seed){ SetFlightView(M, Seed); });
	if (R.IsError() || R.Tell() != R.TotalSize() || !Run.bSortie || !Archive.Hangar.Problem(Sortie.Fit).IsEmpty())
	{
		ResetToHangar();
		bCannotResume = true;
		Notice = TEXT("出击记录损坏。按 M 放弃该次出击，保留永久仓库。");
		return;
	}
	if (Run.HUD.Phase == EThunderHUDPhase::Paused) Run.HUD.Phase = EThunderHUDPhase::Flying;
	bCannotResume = false;
	Notice.Reset();
	SinceSave = 0;
	RefreshHUD();
}
void AFlightPawn::EndPlay(const EEndPlayReason::Type Reason)
{
	if ((Run.bSortie && !bAccounted) || bNeedsSave) Checkpoint();
	Super::EndPlay(Reason);
}
