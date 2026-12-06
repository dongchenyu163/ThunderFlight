#include "ThunderHUD.h"

#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

namespace
{
const FLinearColor Panel(FColor(12, 25, 39, 239));
const FLinearColor Tile(FColor(28, 48, 62));
const FLinearColor Rule(FColor(77, 105, 116));
const FLinearColor Paper(FColor(245, 244, 230));
const FLinearColor Muted(FColor(177, 202, 202));
const FLinearColor Coral(FColor(255, 121, 91));
const FLinearColor Aqua(FColor(129, 232, 216));
const FLinearColor Gold(FColor(255, 205, 110));

FString Ratio(int32 Current, int32 Maximum)
{
	return FString::Printf(TEXT("%d / %d"), Current, Maximum);
}

FLinearColor RarityColor(const FString& Rarity)
{
	if (Rarity.Contains(TEXT("史诗"))) return FLinearColor(FColor(214, 174, 255));
	if (Rarity.Contains(TEXT("遗物")) || Rarity.Contains(TEXT("分支"))) return Gold;
	if (Rarity.Contains(TEXT("稀有"))) return Aqua;
	return Paper;
}

FLinearColor BuildColor(const FString& Tag, FLinearColor Fallback)
{
	if (Tag.Contains(TEXT("校准"))) return Aqua;
	if (Tag.Contains(TEXT("爆破"))) return Coral;
	if (Tag.Contains(TEXT("电弧"))) return FLinearColor(FColor(214, 174, 255));
	return Fallback;
}

FString ItemNames(const TArray<FThunderHUDItem>& Items)
{
	if (Items.IsEmpty()) return TEXT("暂无");
	TArray<FString> Names;
	for (const FThunderHUDItem& Item : Items) Names.Add(Item.Name);
	return FString::Join(Names, TEXT("  ·  "));
}

const TCHAR* ModeName(EThunderFlightMode Mode)
{
	return Mode == EThunderFlightMode::FreeFlight ? TEXT("自由飞行") : TEXT("经典纵版");
}

FString RangeText(float Meters)
{
	return Meters >= 1000.f ? FString::Printf(TEXT("%.1f km"), Meters / 1000.f)
		: FString::Printf(TEXT("%.0f m"), Meters);
}

struct FFlightOverlay
{
	AThunderHUD& HUD;
	UCanvas& Canvas;
	UFont* Body;
	UFont* Display;
	const FThunderHUDState& State;
	const float Scale;
	const float Width;
	const float Height;

	FFlightOverlay(AThunderHUD& InHUD, UCanvas& InCanvas, UFont* InBody, UFont* InDisplay)
		: HUD(InHUD), Canvas(InCanvas), Body(InBody), Display(InDisplay), State(InHUD.State),
		  Scale(FMath::Min(InCanvas.ClipX / 1120.f, InCanvas.ClipY / 650.f)),
		  Width(InCanvas.ClipX / Scale), Height(InCanvas.ClipY / Scale)
	{
	}

	void Rect(float X, float Y, float W, float H, FLinearColor Color)
	{
		HUD.DrawRect(Color, X * Scale, Y * Scale, W * Scale, H * Scale);
	}

	void Line(float X1, float Y1, float X2, float Y2, FLinearColor Color, float Thickness = 1.f)
	{
		HUD.DrawLine(X1 * Scale, Y1 * Scale, X2 * Scale, Y2 * Scale, Color, Thickness * Scale);
	}

	float FontScale(UFont* Font, float HeightInPixels) const
	{
		return HeightInPixels / FMath::Max(1.f, Font->GetMaxCharHeight());
	}

	float TextWidth(const FString& Value, float Size, UFont* Font) const
	{
		float W, H;
		Canvas.TextSize(Font, Value, W, H);
		return W * FontScale(Font, Size);
	}

	void Text(const FString& Value, float X, float Y, float Size, FLinearColor Color, UFont* Font = nullptr,
		float MaxWidth = 0.f)
	{
		Font = Font ? Font : Body;
		if (MaxWidth > 0.f)
		{
			const float W = TextWidth(Value, Size, Font);
			if (W > MaxWidth) Size *= MaxWidth / W;
		}
		const float S = FontScale(Font, Size) * Scale;
		Canvas.K2_DrawText(Font, Value, FVector2D(X * Scale, Y * Scale), FVector2D(S, S),
			Color, 0.f, FLinearColor::Transparent, FVector2D::ZeroVector);
	}

	void RightText(const FString& Value, float Right, float Y, float Size, FLinearColor Color)
	{
		Text(Value, Right - TextWidth(Value, Size, Body), Y, Size, Color);
	}

	void Paragraph(const FString& Value, float X, float Y, float W, float Size = 20.f, FLinearColor Color = Paper)
	{
		FString Row;
		float RowWidth = 0.f;
		const float S = FontScale(Body, Size);
		for (const TCHAR C : Value)
		{
			float GlyphWidth = 0.f, GlyphHeight = 0.f;
			Body->GetCharSize(C, GlyphWidth, GlyphHeight);
			GlyphWidth *= S;
			if (C == TEXT('\n') || (!Row.IsEmpty() && RowWidth + GlyphWidth > W))
			{
				Text(Row, X, Y, Size, Color);
				Y += Size + 3.f;
				Row.Reset();
				RowWidth = 0.f;
			}
			if (C != TEXT('\n'))
			{
				Row.AppendChar(C);
				RowWidth += GlyphWidth;
			}
		}
		Text(Row, X, Y, Size, Color);
	}

	void Bar(float X, float Y, float W, float H, float Value, float Maximum, FLinearColor Color)
	{
		Rect(X, Y, W, H, Tile);
		const float Fraction = Maximum > 0.f ? FMath::Clamp(Value / Maximum, 0.f, 1.f) : 0.f;
		if (Fraction > 0.f) Rect(X, Y, W * Fraction, H, Color);
	}

	void Key(const TCHAR* Binding, float X, float Y, float W, FLinearColor Fill)
	{
		Rect(X, Y, W, 26, Fill);
		const FString Value(Binding);
		Text(Value, X + (W - TextWidth(Value, 18.f, Display)) * 0.5f, Y + 3, 18, Panel, Display);
	}

	void Briefing()
	{
		const float X = 32.f;
		const float Y = (Height - 550.f) * .5f, W = 493;
		Rect(X, Y, W, 550, Panel);
		Rect(X, Y, 82, 4, Coral);
		Text(TEXT("雷霆航线   /   群岛战役"), X + 26, Y + 22, 24, Paper);
		Text(TEXT("THUNDER"), X + 21, Y + 51, 76, Paper, Display);
		Text(TEXT("FLIGHT"), X + 21, Y + 105, 76, Coral, Display);
		RightText(FString::Printf(TEXT("库存  %d 零件"), State.BankedParts), X + W - 26, Y + 144, 18, Gold);
		Line(X + 26, Y + 183, X + W - 26, Y + 183, Rule);
		Text(State.bSuspended ? TEXT("出击记录已保存") : State.SectorName, X + 26, Y + 203, 32, Paper);
		RightText(FString::Printf(TEXT("已解锁  %d / 4"), State.Unlocked), X + W - 26, Y + 214, 18, Aqua);
		if (State.bSuspended)
		{
			Paragraph(TEXT("当前战区、机体状态和已选奖励已保存。继续可回到离开时的节点。"), X + 27, Y + 259, W - 54, 21, Muted);
			Key(TEXT("ENTER"), X + 27, Y + 354, 72, Aqua);
			Text(TEXT("继续上次出击"), X + 111, Y + 351, 26, Paper);
		}
		else
		{
			Text(FString::Printf(TEXT("← → 选择投送战区     ·     %s / %s专精"), *State.FrameName, *State.SchoolName), X + 27, Y + 251, 19, Muted);
			Rect(X + 25, Y + 291, W - 50, 52, Tile);
			Key(TEXT("H"), X + 37, Y + 304, 32, Gold);
			Text(TEXT("机库装配"), X + 82, Y + 301, 24, Paper);
			RightText(TEXT("挂点 / 技能 / 制造"), X + W - 39, Y + 307, 17, Muted);
			Key(TEXT("ENTER"), X + 27, Y + 371, 66, Coral);
			Text(TEXT("经典纵版出击"), X + 104, Y + 371, 21, Paper);
			Key(TEXT("F"), X + 267, Y + 371, 30, Aqua);
			Text(TEXT("自由飞行出击"), X + 308, Y + 371, 21, Paper);
			Paragraph(TEXT("完成巡逻后选择航线。装备拾取即入库，前线返航保留全部零件，战败保留一半。"), X + 27, Y + 422, W - 54, 19, Muted);
			Text(TEXT("Shift + Enter / F   ·   原版四区连续远征"), X + 27, Y + 501, 17, Muted);
		}
		if (!State.Status.IsEmpty()) Text(State.Status, X + 27, Y + 527, 16, Gold, Body, W - 54);
	}

	void Workshop()
	{
		const float W = 920, H = 540, X = (Width - W) / 2, Y = (Height - H) / 2;
		Rect(0, 0, Width, Height, FLinearColor(FColor(5, 15, 22, 160)));
		Rect(X, Y, W, H, Panel);
		Rect(X, Y, 86, 4, Gold);
		Text(State.bSortie ? TEXT("前线换装") : TEXT("机库装配"), X + 25, Y + 19, 38, Paper);
		RightText(FString::Printf(TEXT("永久仓库    %d 零件"), State.BankedParts), X + W - 26, Y + 29, 21, Gold);
		Line(X + 25, Y + 73, X + W - 25, Y + 73, Rule);
		for (int32 I = 0; I < State.FitRows.Num(); ++I)
		{
			float Top = Y + 89 + I * 37;
			const bool Selected = State.FitRow == I;
			if (Selected) { Rect(X + 25, Top, 430, 35, Tile); Rect(X + 25, Top, 3, 35, Aqua); }
			Text(State.FitRows[I].Name, X + 37, Top + 6, 18, Selected ? Aqua : Muted);
			Text(State.FitRows[I].Effect, X + 152, Top + 4, 22, Paper, Body, 276);
			if (Selected) Text(TEXT("‹ ›"), X + 426, Top + 6, 17, Aqua);
		}
		const float Col = X + 481, CW = W - 507;
		Text(TEXT("挂载预算"), Col, Y + 91, 24, Paper);
		RightText(TEXT("相较已应用配装"), Col + CW, Y + 96, 16, Muted);
		int32 Values[] = {State.Weight, State.Power}, Limits[] = {State.WeightLimit, State.PowerLimit};
		const int32 Changes[] = {State.WeightChange, State.PowerChange};
		for (int32 I = 0; I < 2; ++I)
		{
			const float Top = Y + 132 + I * 49;
			const auto C = Values[I] > Limits[I] ? Coral : Aqua;
			Text(I ? TEXT("额定供电") : TEXT("总重量"), Col, Top, 19, Muted);
			Text(FString::Printf(TEXT("%+d"), Changes[I]), Col + 105, Top, 19,
				Changes[I] == 0 ? Muted : Changes[I] > 0 ? Gold : Aqua);
			RightText(Ratio(Values[I], Limits[I]), Col + CW, Top, 19, C);
			Bar(Col, Top + 28, CW, 5, Values[I], Limits[I], C);
		}
		if (!State.FirePreview.IsEmpty())
		{
			Text(State.FirePreview, Col, Y + 239, 21, Aqua, Body, CW);
			Text(State.HeatPreview, Col, Y + 272, 17, Muted, Body, CW);
			Paragraph(State.FitHelp, Col, Y + 307, CW, 17, Paper);
		}
		else Paragraph(State.FitHelp, Col, Y + 243, CW, 20, Paper);
		Text(State.Status.IsEmpty() ? TEXT("配装可用") : State.Status, Col, Y + 384, 19, State.bValidFit ? Gold : Coral, Body, CW);
		Line(X + 25, Y + 430, X + W - 25, Y + 430, Rule);
		Text(TEXT("↑ ↓ 选择挂点    ← → 更换    Enter 应用    Backspace 取消"), X + 26, Y + 451, 21, Aqua);
		Text(State.bSortie ? TEXT("换装保留耐久比例、热量和已有冷却。") :
			TEXT("U 制造 / 升阶    B 切换主炮分支    F1–F3 载入配装    Shift + F1–F3 保存配装"), X + 26, Y + 494, 18, Muted);
	}

	void RouteMap()
	{
		const float W = 910, H = 490, X = (Width - W) / 2, Y = (Height - H) / 2;
		Rect(0, 0, Width, Height, FLinearColor(FColor(4, 14, 24, 152)));
		Rect(X, Y, W, H, Panel); Rect(X, Y, 85, 4, Aqua);
		Text(State.SectorName, X + 25, Y + 18, 36, Paper);
		RightText(FString::Printf(TEXT("航图  /  %s"), *State.EncounterName), X + W - 25, Y + 31, 21, Aqua);
		const float CenterY = Y + 156;
		const TCHAR* Labels[] = {TEXT("巡逻"), TEXT("补给分路"), TEXT("前线整备"), TEXT("旗舰前哨"), TEXT("旗舰")};
		auto Point = [&](int32 I, int32 Branch){return FVector2D(X + 79 + I * 188, CenterY + Branch * 31);};
		auto Fork = [](int32 I){return I == 1 || I == 3;};
		auto Visited = [&](int32 I,int32 Side)
		{
			if (I >= State.Wave) return false;
			return !Fork(I) || State.BranchTaken[I / 2] == (Side < 0 ? 0 : 1);
		};
		for (int32 I = 0; I < 4; ++I)
			for (int32 S : {-1,1})
			{
				const auto A = Point(I,Fork(I) ? S : 0), B = Point(I+1,Fork(I+1) ? S : 0);
				const bool Chosen = Visited(I,S) && Visited(I+1,S);
				Line(A.X,A.Y,B.X,B.Y,Chosen ? Aqua : Rule,2);
			}
		for (int32 I = 0; I < 5; ++I)
		{
			const auto C = I == State.Wave ? Gold : I < State.Wave ? Aqua : Muted;
			for (int32 S : {-1,1})
			{
				const auto P = Point(I,Fork(I) ? S : 0);
				Rect(P.X-6, P.Y-6, 12, 12, I < State.Wave && !Visited(I,S) ? Rule : C);
				if (Fork(I) && I == State.Wave) Text(S < 0 ? TEXT("1") : TEXT("2"),P.X+10,P.Y-10,17,Gold);
			}
			const auto P = Point(I,0);
			Text(Labels[I],P.X - TextWidth(Labels[I],18,Body)/2,Y+75,18,C);
		}
		for (int32 I = 0; I < State.Choices.Num() && I < 2; ++I)
		{
			const float CX = X + 25 + I * 438, CW = 423;
			const auto& Card = State.Choices[I];
			Rect(CX, Y + 228, CW, 161, Tile);
			Key(I == 0 ? TEXT("1") : TEXT("2"), CX + 15, Y + 243, 31, I == 0 ? Aqua : Gold);
			Text(Card.Name,CX + 60,Y + 240,26,Paper);
			RightText(Card.Rarity,CX + CW - 15,Y + 248,17,Muted);
			Text(Card.BuildTag,CX + 16,Y + 287,19,Gold);
			Paragraph(Card.Description,CX + 16,Y + 319,CW - 32,18,Paper);
		}
		Text(State.Wave == 1 ? TEXT("下一站可在前线整备并安全返航。") : TEXT("下一站进入旗舰会战。"), X + 26,Y + 410,19,Muted);
		Text(TEXT("1 / 2 确认路线"), X + 26,Y + 450,21,Aqua);
		RightText(TEXT("X 保存并离开"),X+W-26,Y+453,17,Muted);
	}

	void Attributes(float X, float Y, float Step)
	{
		const TCHAR* Labels[] = { TEXT("攻击"), TEXT("射速 / 秒"), TEXT("暴击率"), TEXT("装甲") };
		const FString Values[] = { FString::Printf(TEXT("%.1f"), State.Attack),
			FString::Printf(TEXT("%.2f"), State.FireRate), FString::Printf(TEXT("%.1f%%"), State.CritChance * 100.f),
			FString::Printf(TEXT("%.1f"), State.Armor) };
		for (int32 Idx = 0; Idx < 4; ++Idx)
		{
			const float Col = X + Step * Idx;
			Text(Labels[Idx], Col, Y, 15, Muted);
			Text(Values[Idx], Col, Y + 18, 25, Paper, Display, Step - 6);
		}
	}

	void FlightInstruments()
	{
		const bool HasAim = !State.AimUV.Equals(FVector2D(-1, -1));
		const FVector2D Sight = HasAim ? State.AimUV : FVector2D(.5, .5);
		const float AX = Sight.X * Width, AY = Sight.Y * Height;
		const FLinearColor SightColor = FLinearColor(FColor(232, 254, 237));
		// Short interrupted arms keep the projectile's line of flight visible.
		Line(AX - 16, AY, AX - 6, AY, SightColor, 2);
		Line(AX + 6, AY, AX + 16, AY, SightColor, 2);
		Line(AX, AY - 13, AX, AY - 5, SightColor, 2);
		Line(AX, AY + 5, AX, AY + 13, SightColor, 2);
		Rect(AX - 1, AY - 1, 2, 2, SightColor);

		if (State.bHasTarget && !State.TargetUV.ContainsNaN())
		{
			const FVector2D Center(Width * .5f, Height * .5f);
			const FVector2D Offset((State.TargetUV.X - .5) * Width, (State.TargetUV.Y - .5) * Height);
			const double Edge = FMath::Min((Center.X - 38.) / FMath::Max(.001, FMath::Abs(Offset.X)),
				(Center.Y - 126.) / FMath::Max(.001, FMath::Abs(Offset.Y)));
			const FVector2D Mark = Center + Offset * FMath::Min(Edge, 1.);
			if (Edge >= 1.)
			{
				for (const int32 SX : {-1, 1})
				{
					for (const int32 SY : {-1, 1})
					{
						Line(Mark.X + SX * 17, Mark.Y + SY * 17, Mark.X + SX * 9, Mark.Y + SY * 17, Coral, 2);
						Line(Mark.X + SX * 17, Mark.Y + SY * 17, Mark.X + SX * 17, Mark.Y + SY * 9, Coral, 2);
					}
				}
			}
			else
			{
				const FVector2D Direction = Offset.GetSafeNormal();
				const FVector2D Wing(-Direction.Y * 7., Direction.X * 7.);
				const FVector2D Base = Mark - Direction * 14.;
				Line(Mark.X, Mark.Y, Base.X + Wing.X, Base.Y + Wing.Y, Coral, 3);
				Line(Mark.X, Mark.Y, Base.X - Wing.X, Base.Y - Wing.Y, Coral, 3);
			}
			const FString Distance = RangeText(State.TargetRange);
			const float LabelW = TextWidth(Distance, 16, Body) + 12;
			const float LX = FMath::Clamp(float(Mark.X) - LabelW * .5f, 7.f, Width - LabelW - 7.f);
			Rect(LX, Mark.Y + 24, LabelW, 21, Panel);
			Text(Distance, LX + 6, Mark.Y + 26, 16, Coral);
		}

		const float Y = 116.f;
		Rect(18, Y, 214, State.ManeuverHint.IsEmpty() ? 36 : 61, Panel);
		Text(FString::Printf(TEXT("空速 %.0f m/s"), State.AirSpeed), 30, Y + 8, 17, Aqua);
		RightText(FString::Printf(TEXT("高度 %.0f m"), State.Altitude), 220, Y + 8, 17, Paper);
		if (!State.ManeuverHint.IsEmpty()) Text(State.ManeuverHint, 30, Y + 36, 16, Gold, Body, 190);
	}

	void CombatMission(float Y)
	{
		const float W = 253.f, X = Width - W - 18.f;
		Rect(X, Y, W, 112, Panel);
		Text(FString::Printf(TEXT("航段 %02d / %02d"), State.Sector, State.SectorCount), X + 12, Y + 7, 18, Aqua);
		RightText(FString::Printf(TEXT("%s %d / %d"), State.bSortie ? TEXT("节点") : TEXT("波次"), State.Wave, State.WaveCount), Width - 30, Y + 8, 17, Muted);
		Text(State.SectorName.IsEmpty() ? TEXT("裂潮群岛") : State.SectorName, X + 12, Y + 30, 23, Paper, Body, 112);
		if (!State.bSortie && !State.EncounterName.IsEmpty())
			Text(State.EncounterName, X + 129, Y + 34, 16, Muted, Body, W - 141);
		if (State.bSortie) RightText(State.Support, Width - 30, Y + 34, 17, Gold);
		for (int32 Idx = 0; Idx < State.SectorCount; ++Idx)
		{
			const float Step = (W - 23) / FMath::Max(1, State.SectorCount);
			Rect(X + 12 + Idx * Step, Y + 61, Step - 3, 4, Idx < State.Sector - 1 ? Aqua : Idx == State.Sector - 1 ? Gold : Rule);
		}
		if (State.bSortie)
			Text(State.EncounterName, X + 12, Y + 77, 20, Paper, Body, W - 24);
		else
		{
			Text(FString::Printf(TEXT("%07d"), State.Score), X + 11, Y + 74, 31, Gold, Display);
			RightText(FString::Printf(TEXT("%d 击破"), State.Kills), Width - 30, Y + 83, 17, Muted);
		}
		const bool HasChain = State.Combo >= 2 && State.ComboTime > 0.f;
		if (HasChain || State.CritTime > 0.f)
		{
			Rect(X, Y + 117, W, 35, Panel);
			if (HasChain)
			{
				const int32 Bonus = FMath::Min(50, (State.Combo - 1) * 5);
				Text(FString::Printf(TEXT("连击 ×%d   +%d%%"), State.Combo, Bonus), X + 10, Y + 125, 18, Gold);
			}
			if (State.CritTime > 0.f)
				RightText(FString::Printf(TEXT("暴击  %d"), State.LastCritDamage), Width - 30, Y + 124, 19, Coral);
		}
	}

	void Cockpit()
	{
		constexpr float X = 18.f, Y = 18.f;
		Rect(X, Y, 214, 88, Panel);
		Text(State.MaxShield > 0 ? TEXT("耐久") : ModeName(State.Mode), X + 12, Y + 7, 18, Paper);
		RightText(Ratio(FMath::CeilToInt(State.HP), FMath::CeilToInt(State.MaxHP)), X + 202, Y + 7, 18, Paper);
		Bar(X + 12, Y + 33, 190, 7, State.HP, State.MaxHP, State.HP <= State.MaxHP * .3f ? Coral : Aqua);
		if (State.MaxShield > 0)
		{
			Text(FString::Printf(TEXT("护盾  %d / %d"), FMath::CeilToInt(State.Shield), FMath::CeilToInt(State.MaxShield)), X+12,Y+45,16,Gold);
			Bar(X+12,Y+66,85,3,State.Shield,State.MaxShield,Gold);
		}
		else Text(FString::Printf(TEXT("LV. %02d"), State.Level), X + 12, Y + 47, 19, Aqua, Display);
		RightText(FString::Printf(TEXT("XP  %s"), *Ratio(State.XP, State.NextXP)), X + 202, Y + 48, 16, Muted);
		Bar(X + 12, Y + 73, 190, 3, State.XP, State.NextXP, Gold);

		CombatMission(Y);
		if (State.Mode == EThunderFlightMode::FreeFlight) FlightInstruments();

		if (State.BossMaxHP > 0 && State.BossHP > 0)
		{
			const float BX = (Width - 340) * .5f;
			Rect(BX, Y, 340, 47, Panel);
			Text(State.BossName.IsEmpty() ? TEXT("敌方旗舰") : State.BossName, BX + 12, Y + 4, 20, Coral, Body, 246);
			RightText(FString::Printf(TEXT("%.0f%%"), 100.f * State.BossHP / State.BossMaxHP), BX + 328, Y + 7, 17, Paper);
			Bar(BX + 12, Y + 31, 316, 5, State.BossHP, State.BossMaxHP, Coral);
		}

		const float Bottom = Height - 77.f;
		if (State.bSortie)
		{
			constexpr float W = 405;
			Rect(X, Bottom - 65, W, 60, Panel);
			Text(FString::Printf(TEXT("热量  %.0f / 100"), State.Heat), X + 11, Bottom - 58, 17, State.bOverheated ? Coral : Muted);
			Bar(X + 12, Bottom - 26, 119, 5, State.Heat, 100, State.bOverheated ? Coral : Gold);
			const auto Ready = [](float Time){ return Time > .05f ? FString::Printf(TEXT("%.1fs"),Time) : FString(TEXT("就绪")); };
			Text(FString::Printf(TEXT("R  %s   %s"), *State.SkillName,*Ready(State.SkillCooldown)), X + 147, Bottom - 58, 18, Aqua);
			Text(FString::Printf(TEXT("空格  规避   %s"), *Ready(State.EvadeCooldown)), X + 147, Bottom - 31, 17, Muted);
			if (State.bOverheated)
				Text(TEXT("副槽过热"), X + W - 76, Bottom - 30, 16, Coral);
			if (State.Mode == EThunderFlightMode::Classic && !State.ManeuverHint.IsEmpty())
			{
				const float NoteW = FMath::Clamp(TextWidth(State.ManeuverHint, 19, Body) + 30.f, 230.f, 540.f);
				Rect((Width-NoteW)/2, 80, NoteW, 34, Panel);
				Text(State.ManeuverHint,(Width-NoteW)/2+14,86,19,Gold,Body,NoteW-28);
			}
		}
		for (int32 Idx = 0; Idx < 3; ++Idx)
		{
			const float Col = X + Idx * 129.f;
			const FThunderHUDWeapon* Weapon = State.Weapons.IsValidIndex(Idx) ? &State.Weapons[Idx] : nullptr;
			const bool Active = Weapon && Weapon->Rank > 0;
			Rect(Col, Bottom, 125, 59, Panel);
			Rect(Col, Bottom, 3, 59, Active ? Aqua : Rule);
			const TCHAR* Binds[] = {State.bAutoMain ? TEXT("主炮 自动") : TEXT("J 主炮"), TEXT("K 左副槽"), TEXT("L 右副槽")};
			Text(State.bSortie ? FString(Binds[Idx]) : FString::Printf(TEXT("武器槽 0%d"), Idx + 1), Col + 10, Bottom + 5, 15, Muted);
			if (Active)
			{
				RightText(State.bSortie && Idx ? (State.GunCooldown[Idx] > .05f ? FString::Printf(TEXT("%.1fs"),State.GunCooldown[Idx]) : FString(TEXT("就绪"))) :
					FString::Printf(TEXT("+%d"), Weapon->Rank), Col + 115, Bottom + 4, 16, Aqua);
			}
			Text(Active ? Weapon->Name : FString(TEXT("空槽")), Col + 10, Bottom + 28, 22, Active ? Paper : Muted, Body, 105);
		}
		Rect(Width - 292, Bottom, 274, 59, Panel);
		Attributes(Width - 280, Bottom + 5, 66);
		const float ReadoutX = 410.f;
		const float ReadoutW = FMath::Min(Width - ReadoutX - 307.f, 330.f);
		Rect(ReadoutX, Bottom, ReadoutW, 59, Panel);
		Text(State.bSortie ? TEXT("T 主炮切换    TAB 构筑    P 暂停") : TEXT("按住 TAB 查看构筑     P 暂停"), ReadoutX + 10, Bottom + 6, 16, Aqua, Body, ReadoutW-20);
		Text(ItemNames(State.Synergies), ReadoutX + 10, Bottom + 28, 19, Paper, Body, ReadoutW - 20);
	}

	void LoadoutRow(float X, float Y, float W)
	{
		const float Cell = (W - 16.f) / 3.f;
		for (int32 I = 0; I < 3; ++I)
		{
			const FThunderHUDWeapon* Slot = State.Weapons.IsValidIndex(I) ? &State.Weapons[I] : nullptr;
			const bool Armed = Slot && Slot->Rank > 0;
			const float SX = X + I * (Cell + 8);
			Rect(SX, Y, Cell, 43, Tile);
			Text(FString::Printf(TEXT("%02d"), I + 1), SX + 10, Y + 10, 20, Muted, Display);
			Text(Armed ? Slot->Name : FString(TEXT("空挂架")), SX + 42, Y + 9, 22, Armed ? Paper : Muted, Body, Cell - 109);
			if (Armed) RightText(FString::Printf(TEXT("Mk.%d"), Slot->Rank), SX + Cell - 10, Y + 14, 16, Aqua);
		}
	}

	void InventoryColumn(const TCHAR* Title, const TArray<FThunderHUDItem>& Items, const TCHAR* Empty,
		float X, float Y, float W, float H, FLinearColor Accent)
	{
		Text(Title, X, Y, 23, Accent);
		Line(X, Y + 32, X + W, Y + 32, Rule);
		if (Items.IsEmpty())
		{
			Text(Empty, X, Y + 48, 18, Muted, Body, W);
			return;
		}
		const float Step = FMath::Min(70.f, (H - 41.f) / Items.Num());
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			const FThunderHUDItem& Item = Items[I];
			const float Top = Y + 41 + Step * I;
			Text(Item.Name, X, Top, FMath::Min(22.f, Step * .43f), BuildColor(Item.Name, Paper), Body, W);
			if (Step >= 62)
				Paragraph(Item.Effect, X, Top + 25, W, 17, Muted);
			else
				Text(Item.Effect, X, Top + Step * .46f, FMath::Min(17.f, Step * .4f), Muted, Body, W);
		}
	}

	void BuildSheet()
	{
		const float W = FMath::Min(1110.f, Width - (Canvas.ClipX < 850.f ? 20.f : 54.f));
		constexpr float H = 514, M = 24, Gutter = 22;
		const float X = (Width - W) * .5f, Y = (Height - H) * .5f;
		Rect(0, 0, Width, Height, FLinearColor(FColor(6, 18, 27, 130)));
		Rect(X, Y, W, H, Panel);
		Rect(X, Y, 86, 4, Aqua);
		Text(TEXT("当前构筑"), X + M, Y + 17, 37, Paper);
		RightText(TEXT("松开 TAB 收起"), X + W - M, Y + 30, 18, Aqua);
		LoadoutRow(X + M, Y + 73, W - 2 * M);
		const float ColWidth = (W - 2 * M - 2 * Gutter) / 3.f;
		InventoryColumn(State.bSortie ? TEXT("本次出击 · 遗物") : TEXT("已装遗物"), State.Equipment, State.bSortie ? TEXT("在前线整备点选择遗物。") : TEXT("完成航段后可选装遗物。"),
			X + M, Y + 137, ColWidth, 285, Gold);
		InventoryColumn(State.bSortie ? TEXT("本次出击 · 协议") : TEXT("已选词缀"), State.Affixes, State.bSortie ? TEXT("战斗节点与经验升级提供协议。") : TEXT("升级时可选择词缀以强化属性。"),
			X + M + ColWidth + Gutter, Y + 137, ColWidth, 285, Paper);
		InventoryColumn(TEXT("流派协同"), State.Synergies, TEXT("从升级卡和装备收集流派标签。"),
			X + M + 2 * (ColWidth + Gutter), Y + 137, ColWidth, 285, Aqua);
		Line(X + M, Y + 431, X + W - M, Y + 431, Rule);
		Attributes(X + M, Y + 449, 130);
		RightText(FString::Printf(TEXT("%s   ·   LV. %02d"), ModeName(State.Mode), State.Level), X + W - M, Y + 470, 20, Muted);
	}

	void PauseMenu()
	{
		if (State.bSortie)
		{
			const float W = 720, H = 356, X = (Width-W)/2, Y = (Height-H)/2;
			Rect(0,0,Width,Height,FLinearColor(FColor(4,13,25,150))); Rect(X,Y,W,H,Panel); Rect(X,Y,82,4,Aqua);
			Text(TEXT("飞行暂停"),X+25,Y+20,38,Paper);
			RightText(FString::Printf(TEXT("待结算  %d 零件"),State.PendingParts),X+W-25,Y+34,20,Gold);
			Line(X+25,Y+80,X+W-25,Y+80,Rule);
			Text(State.Mode == EThunderFlightMode::FreeFlight ? TEXT("W/S 俯仰    A/D 偏航    Q/E 滚转    Shift 加速    Ctrl 减速") :
				TEXT("WASD / 方向键移动    Shift 精细移动"),X+25,Y+101,20,Paper);
			Text(TEXT("T 切换主炮自动 / 手动    J 主炮    K / L 副槽    R 技能    空格 规避"),X+25,Y+142,20,Aqua,Body,W-50);
			Text(TEXT("岛柱阻挡直射与锁定。脱离近敌后长按 Backspace 2.5 秒可紧急撤退。"),X+25,Y+186,18,Muted,Body,W-50);
			Line(X+25,Y+234,X+W-25,Y+234,Rule);
			Text(TEXT("P 继续    X 保存出击并回机库"),X+25,Y+257,22,Paper);
			Text(TEXT("M 放弃出击    ·    保留一半待结算零件及全部已获得装备、技能"),X+25,Y+304,18,Gold);
			return;
		}
		constexpr float W = 552, H = 240;
		const float X = (Width - W) * .5f, Y = (Height - H) * .5f;
		Rect(0, 0, Width, Height, FLinearColor(FColor(4, 13, 25, 150)));
		Rect(X, Y, W, H, Panel);
		Rect(X, Y, 82, 4, Aqua);
		Text(TEXT("飞行暂停"), X + 25, Y + 19, 40, Paper);
		RightText(ModeName(State.Mode), X + W - 25, Y + 36, 21, Aqua);
		Line(X + 25, Y + 78, X + W - 25, Y + 78, Rule);
		if (State.Mode == EThunderFlightMode::FreeFlight)
		{
			Text(TEXT("W 抬头 / S 低头    A/D 偏航    Q/E 滚转"), X + 25, Y + 96, 21, Paper);
			Text(TEXT("Shift 加速    Ctrl 减速    按住 Tab 查看构筑"), X + 25, Y + 131, 18, Muted);
		}
		else
		{
			Text(TEXT("WASD 或方向键移动    Shift 慢速微调"), X + 25, Y + 96, 21, Paper);
			Text(TEXT("武器自动射击    按住 Tab 查看构筑"), X + 25, Y + 131, 18, Muted);
		}
		Key(TEXT("P"), X + 25, Y + 190, 36, Aqua);
		Text(TEXT("继续飞行"), X + 73, Y + 190, 22, Paper);
		Key(TEXT("M"), X + 267, Y + 190, 36, Coral);
		Text(TEXT("结束本局并返回标题"), X + 316, Y + 192, 19, Paper, Body, W - 340);
	}

	void Enhancement()
	{
		const bool IsLoadout = State.Phase == EThunderHUDPhase::Loadout;
		const bool Service = State.Phase == EThunderHUDPhase::Service;
		constexpr float W = 972, H = 420, Margin = 25, Gutter = 12;
		const float X = (Width - W) * .5f, Y = (Height - H) * .5f;
		const FLinearColor StageColor = IsLoadout || Service ? Gold : Aqua;
		Rect(0, 0, Width, Height, FLinearColor(FColor(5, 17, 30, 155)));
		Rect(X, Y, W, H, Panel);
		Rect(X, Y, 85, 4, StageColor);
		const bool IsSpecialization = !IsLoadout && State.Level % 5 == 0;
		Text(Service ? TEXT("前线整备") : State.bSortie ? TEXT("选择临时协议") : IsLoadout ? TEXT("战间装备选择") : IsSpecialization ? TEXT("选择流派专精") : TEXT("选择升级"), X + Margin, Y + 16, 36, Paper);
		RightText(FString::Printf(TEXT("航段 %02d / %02d    ·    LV. %02d"), State.Sector, State.SectorCount, State.Level),
			X + W - Margin, Y + 27, 21, StageColor);
		Text(Service ? FString::Printf(TEXT("机体已修复 20%% 上限。选择遗物继续航行，或携 %d 零件返航。"), State.PendingParts) :
			State.bSortie ? State.EncounterName + TEXT("    ·    协议仅在本次出击生效") : IsLoadout ? FString(TEXT("选择一件装备，带入后续航段。")) : FString(TEXT("选择一项改造，本局立即生效。")), X + Margin, Y + 62, 18, Muted,Body,W-2*Margin);
		const float CardW = (W - 2 * Margin - Gutter * 2) / 3.f;
		for (int32 Idx = 0; Idx < FMath::Min(3, State.Choices.Num()); ++Idx)
		{
			const FThunderHUDChoice& Choice = State.Choices[Idx];
			const FLinearColor Accent = RarityColor(Choice.Rarity);
			const float CX = X + Margin + (CardW + Gutter) * Idx;
			const float CY = Y + 98;
			Rect(CX, CY, CardW, 204, Tile);
			Rect(CX, CY, CardW, 3, Accent);
			const FString Num = FString::FromInt(Idx + 1);
			Key(*Num, CX + 13, CY + 15, 30, Accent);
			RightText(Choice.Rarity, CX + CardW - 14, CY + 17, 18, Accent);
			Text(Choice.Name, CX + 13, CY + 53, 27, Paper, Body, CardW - 26);
			if (!Choice.BuildTag.IsEmpty()) Text(Choice.BuildTag, CX + 13, CY + 87, 18, BuildColor(Choice.BuildTag, StageColor), Body, CardW - 26);
			Paragraph(Choice.Description, CX + 13, CY + 118, CardW - 26, 18);
		}
		Text(TEXT("当前协同"), X + Margin, Y + 317, 17, Muted);
		Text(ItemNames(State.Synergies), X + Margin + 82, Y + 316, 19, Paper, Body, W - 2 * Margin - 82);
		Line(X + Margin, Y + 348, X + W - Margin, Y + 348, Rule);
		if (State.bSortie)
		{
			Text(Service ? TEXT("1 / 2 / 3 选择遗物并继续") : TEXT("1 / 2 / 3 选择协议"), X + Margin,Y+370,21,StageColor);
			Text(Service ? TEXT("H 前线换装     M 安全返航") : FString::Printf(TEXT("Z 重抽  ·  剩余 %d 次"),State.Rerolls), X + Margin + 300,Y+370,20,Gold);
			RightText(TEXT("TAB 构筑    X 保存离开"),X+W-Margin,Y+373,17,Muted);
		}
		else
		{
			Text(TEXT("按 1 / 2 / 3 装配"), X + Margin, Y + 370, 22, StageColor);
			Text(TEXT("按住 TAB 对比当前构筑"), X + Margin + 208, Y + 373, 18, Muted);
			Attributes(X + W - 401, Y + 359, 95);
		}
	}

	void Debrief()
	{
		const bool Won = State.Phase == EThunderHUDPhase::Victory;
		if (State.bSortie)
		{
			const float W = 784, H = 470, X = (Width-W)/2, Y = (Height-H)/2;
			const FLinearColor Accent = State.Phase == EThunderHUDPhase::Defeat ? Coral : Aqua;
			Rect(0,0,Width,Height,FLinearColor(FColor(4,13,25,145))); Rect(X,Y,W,H,Panel); Rect(X,Y,86,4,Accent);
			Text(State.SectorName + TEXT("   /   出击报告"),X+27,Y+23,20,Muted);
			RightText(FString::Printf(TEXT("节点 %d / 5     %d 击破"),State.Wave,State.Kills),X+W-27,Y+23,19,Muted);
			Text(Won ? TEXT("旗舰击破") : State.Phase == EThunderHUDPhase::Returned ? TEXT("已返航") : TEXT("战机损失"),X+25,Y+57,45,Paper);
			RightText(FString::Printf(TEXT("+%d 零件"),State.SettledParts),X+W-27,Y+69,31,Gold);
			Line(X+27,Y+121,X+W-27,Y+121,Rule);
			Text(TEXT("新入库"),X+27,Y+146,20,Gold);
			Text(State.LootReport.IsEmpty() ? TEXT("本次未发现新型号或技能") : State.LootReport,X+124,Y+143,22,Paper,Body,W-155);
			Text(TEXT("战区记录"),X+27,Y+202,20,Aqua);
			Text(Won && State.Sector < 4 ? FString::Printf(TEXT("已开放第 %d 战区投送"), State.Sector+1) :
				State.NodeReport.IsEmpty() ? FString(TEXT("外围巡逻未完成")) : State.NodeReport,X+124,Y+201,21,Paper,Body,W-155);
			Text(FString::Printf(TEXT("弱点命中  %d      装甲命中  %d      副武器过热  %.1f 秒"),State.WeakHits,State.ArmorHits,State.OverheatSeconds),
				X+27,Y+266,20,Muted);
			Text(FString::Printf(TEXT("旗舰支援  ·  %s       机库库存  ·  %d 零件"),*State.Support,State.BankedParts),X+27,Y+310,20,Muted);
			Line(X+27,Y+358,X+W-27,Y+358,Rule);
			Key(TEXT("M"),X+27,Y+387,35,Aqua); Text(TEXT("回机库整备"),X+75,Y+386,23,Paper);
			Key(TEXT("R"),X+300,Y+387,35,Muted); Text(TEXT("同战区再次出击"),X+348,Y+386,23,Paper);
			Text(State.Status.IsEmpty() ? TEXT("永久装备与已学技能已保留，本次协议与遗物结束。") : State.Status,X+27,Y+435,17,Gold);
			return;
		}
		const FLinearColor Accent = Won ? Aqua : Coral;
		constexpr float W = 738, H = 462;
		const float X = (Width - W) * .5f, Y = (Height - H) * .5f;
		Rect(0, 0, Width, Height, FLinearColor(FColor(5, 17, 30, 135)));
		Rect(X, Y, W, H, Panel);
		Rect(X, Y, 86, 4, Accent);
		Text(FString::Printf(TEXT("%s   /   任务报告"), ModeName(State.Mode)), X + 27, Y + 23, 19, Muted);
		RightText(FString::Printf(TEXT("航段 %02d / %02d    ·    波次 %d / %d"), State.Sector, State.SectorCount, State.Wave, State.WaveCount),
			X + W - 28, Y + 24, 18, Muted);
		Text(Won ? TEXT("任务完成") : TEXT("战机损失"), X + 25, Y + 53, 47, Paper);
		Line(X + 28, Y + 118, X + W - 28, Y + 118, Rule);
		Text(TEXT("总分"), X + 28, Y + 139, 19, Muted);
		Text(FString::Printf(TEXT("%07d"), State.Score), X + 25, Y + 159, 56, Gold, Display);
		RightText(FString::Printf(TEXT("%d 击破    ·    LV. %02d"), State.Kills, State.Level), X + W - 28, Y + 163, 24, Paper);
		RightText(FString::Printf(TEXT("最长连击  ×%d"), State.BestCombo), X + W - 28, Y + 196, 19, Aqua);
		LoadoutRow(X + 28, Y + 231, W - 56);
		Text(TEXT("装备"), X + 28, Y + 294, 20, Gold);
		Text(ItemNames(State.Equipment), X + 92, Y + 294, 20, Paper, Body, W - 122);
		Text(TEXT("协同"), X + 28, Y + 332, 20, Aqua);
		Text(ItemNames(State.Synergies), X + 92, Y + 332, 20, Paper, Body, W - 122);
		Line(X + 28, Y + 383, X + W - 28, Y + 383, Rule);
		Key(TEXT("R"), X + 28, Y + 409, 36, Accent);
		Text(TEXT("同模式重开"), X + 78, Y + 409, 22, Paper);
		Key(TEXT("M"), X + 292, Y + 409, 36, Muted);
		Text(TEXT("返回标题"), X + 340, Y + 409, 22, Paper);
	}
};
}

AThunderHUD::AThunderHUD()
{
	BodyFont = CreateDefaultSubobject<UFont>(TEXT("FlightInterfaceRegular"));
	DisplayFont = CreateDefaultSubobject<UFont>(TEXT("FlightInterfaceDisplay"));
	for (UFont* Font : { BodyFont.Get(), DisplayFont.Get() })
	{
		Font->FontCacheType = EFontCacheType::Runtime;
		Font->RuntimeFontSource = ERuntimeFontSource::CoreStyleDefault;
	}
	BodyFont->LegacyFontSize = 22;
	BodyFont->LegacyFontName = TEXT("Regular");
	DisplayFont->LegacyFontSize = 44;
	DisplayFont->LegacyFontName = TEXT("BlackItalic");
}

void AThunderHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || Canvas->ClipX <= 0.f || Canvas->ClipY <= 0.f) return;
	FFlightOverlay Overlay(*this, *Canvas, BodyFont, DisplayFont);
	if (State.bEditing) { Overlay.Workshop(); return; }
	switch (State.Phase)
	{
	case EThunderHUDPhase::Briefing: Overlay.Briefing(); break;
	case EThunderHUDPhase::Flying:
		Overlay.Cockpit();
		break;
	case EThunderHUDPhase::Paused:
		Overlay.Cockpit();
		Overlay.PauseMenu();
		break;
	case EThunderHUDPhase::Upgrade:
	case EThunderHUDPhase::Service:
	case EThunderHUDPhase::Loadout: Overlay.Enhancement(); break;
	case EThunderHUDPhase::Route: Overlay.RouteMap(); break;
	case EThunderHUDPhase::Returned:
	case EThunderHUDPhase::Victory:
	case EThunderHUDPhase::Defeat: Overlay.Debrief(); break;
	}
	if (State.Phase == EThunderHUDPhase::Flying || State.Phase == EThunderHUDPhase::Paused ||
		State.Phase == EThunderHUDPhase::Upgrade || State.Phase == EThunderHUDPhase::Loadout || State.Phase == EThunderHUDPhase::Service)
	{
		const APlayerController* PC = GetOwningPlayerController();
		if (PC && PC->IsInputKeyDown(EKeys::Tab)) Overlay.BuildSheet();
	}
}
