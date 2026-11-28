// Owner: C7 (menus and settings). See PtMenuWidget.h. The pages follow ue/mockups/main_menu.html,
// game_setup.html and settings.html.

#include "Menu/PtMenuWidget.h"

#include "Audio/PtAudioSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "Menu/PtGameSetupModel.h"
#include "Menu/SPtMenuWidgets.h"
#include "Settings/PtUserSettings.h"
#include "Styling/CoreStyle.h"
#include "Table/PtTableSubsystem.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PtMenu"

namespace
{
	TSharedRef<SWidget> PageTitle(const FText& Text, EHorizontalAlignment Align = HAlign_Left)
	{
		return SNew(STextBlock).Text(Text).Font(PtMenuStyle::Bold()).ColorAndOpacity(PtMenuStyle::Text()).Justification(Align == HAlign_Center ? ETextJustify::Center : ETextJustify::Left);
	}

	TSharedRef<SWidget> SectionTitle(const FText& Text)
	{
		return SNew(STextBlock).Text(Text).Font(PtMenuStyle::Bold()).ColorAndOpacity(PtMenuStyle::Dim());
	}

	TSharedRef<SWidget> Note(const FText& Text)
	{
		return SNew(STextBlock).Text(Text).Font(PtMenuStyle::Body()).ColorAndOpacity(PtMenuStyle::Dim()).AutoWrapText(true);
	}

	/** A row on the left, what it does on the right (the settings table of the mockups). */
	TSharedRef<SWidget> RowWithText(const TSharedRef<SPtRow>& Row, const FText& Text, float RowWidth)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(RowWidth)[Row]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(14.0f, 0.0f, 0.0f, 0.0f)
			[
				Note(Text)
			];
	}

	TSharedRef<SWidget> InPanel(const TSharedRef<SWidget>& Content)
	{
		return SNew(SBorder).BorderImage(PtMenuStyle::PanelBrush()).Padding(FMargin(8.0f, 8.0f))[Content];
	}

	TArray<FText> Texts(std::initializer_list<const TCHAR*> Strings)
	{
		TArray<FText> Out;
		for (const TCHAR* String : Strings)
		{
			Out.Add(FText::FromString(String));
		}
		return Out;
	}

	/** The frame rate choices (0 is unlimited), with the current value among them. */
	TArray<int32> FrameRateChoices(int32 Current)
	{
		TArray<int32> Values = {0, 30, 45, 60, 90, 120, 144, 165, 240};
		Values.AddUnique(Current);
		Values.Sort([](int32 A, int32 B) { return (A == 0 ? INT32_MAX : A) < (B == 0 ? INT32_MAX : B); });
		return Values;
	}

	TArray<FText> FrameRateTexts(const TArray<int32>& Values)
	{
		TArray<FText> Texts;
		for (int32 Value : Values)
		{
			Texts.Add(Value == 0 ? LOCTEXT("Unlimited", "Unlimited") : FText::FromString(FString::Printf(TEXT("%d fps"), Value)));
		}
		return Texts;
	}

	EWindowMode::Type WindowModeAt(int32 Index)
	{
		switch (Index)
		{
		case 1:
			return EWindowMode::WindowedFullscreen;
		case 2:
			return EWindowMode::Fullscreen;
		default:
			return EWindowMode::Windowed;
		}
	}

	int32 IndexOfWindowMode(EWindowMode::Type Mode)
	{
		switch (Mode)
		{
		case EWindowMode::WindowedFullscreen:
			return 1;
		case EWindowMode::Fullscreen:
			return 2;
		default:
			return 0;
		}
	}
}

void UPtMenuWidget::Init(UPtMenuSubsystem* InOwner)
{
	Owner = InOwner;
}

TSharedRef<SWidget> UPtMenuWidget::RebuildWidget()
{
	SAssignNew(Root, SPtMenuRoot);
	if (Page != EPtMenuPage::None)
	{
		Build();
	}
	return Root.ToSharedRef();
}

void UPtMenuWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Root.Reset();
}

void UPtMenuWidget::ShowPage(EPtMenuPage NewPage)
{
	Page = NewPage;
	RefocusIndex = INDEX_NONE;
	bWantFocus = true;
	if (Root.IsValid())
	{
		Build();
	}
}

void UPtMenuWidget::FocusRow(int32 Index)
{
	if (Root.IsValid())
	{
		if (const TSharedPtr<SWidget> Row = Root->GetFocusable(Index))
		{
			Root->FocusWidget(Row.ToSharedRef());
		}
	}
}

void UPtMenuWidget::RequestRefresh()
{
	if (Root.IsValid())
	{
		RefocusIndex = Root->GetFocusedIndex();
	}
	bRefreshPending = true;
}

void UPtMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!Root.IsValid())
	{
		return;
	}
	if (bRefreshPending)
	{
		bRefreshPending = false;
		const int32 Keep = RefocusIndex;
		Build();
		if (Keep != INDEX_NONE && Keep < Root->NumFocusables())
		{
			if (const TSharedPtr<SWidget> Row = Root->GetFocusable(Keep))
			{
				bWantFocus = !FSlateApplication::Get().SetKeyboardFocus(Row, EFocusCause::Navigation);
			}
		}
		else
		{
			bWantFocus = true;
		}
	}
	if (bWantFocus && Root->NumFocusables() > 0)
	{
		bWantFocus = !Root->FocusFirst();
	}
}

void UPtMenuWidget::Build()
{
	Root->ResetFocusList();
	switch (Page)
	{
	case EPtMenuPage::Main:
		Root->SetPage(BuildMain(), 0.88f, true);
		break;
	case EPtMenuPage::Pause:
		Root->SetPage(BuildPause(), 0.62f, true);
		break;
	case EPtMenuPage::Setup:
		Root->SetPage(BuildSetup(), 0.92f, false);
		break;
	case EPtMenuPage::Settings:
		Root->SetPage(BuildSettings(), 0.92f, false);
		break;
	default:
		Root->SetPage(SNullWidget::NullWidget, 0.0f, true);
		break;
	}
}

// ------------------------------------------------------------------------------------
// Main menu and pause menu: a few buttons and a line for the highlighted one.

TSharedRef<SWidget> UPtMenuWidget::BuildMain()
{
	const TWeakObjectPtr<UPtMenuSubsystem> Weak = Owner;
	const TWeakPtr<SPtMenuRoot> WeakRoot = Root;

	Root->SetOnEscape([Weak]() { if (Weak.IsValid()) { Weak->RequestQuitGame(); } });
	Root->AddShortcut(EKeys::N, [Weak]() { if (Weak.IsValid()) { Weak->NavigateTo(EPtMenuPage::Setup); } });

	const TSharedRef<SPtButton> NewGame = SNew(SPtButton)
		.Label(LOCTEXT("NewGame", "New Game"))
		.Description(LOCTEXT("NewGameDesc", "Play some pool. Shortcut: n"))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->NavigateTo(EPtMenuPage::Setup); } });
	const TSharedRef<SPtButton> Settings = SNew(SPtButton)
		.Label(LOCTEXT("Settings", "Settings"))
		.Description(LOCTEXT("SettingsDesc", "View and edit available settings."))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->NavigateTo(EPtMenuPage::Settings); } });
	const TSharedRef<SPtButton> Quit = SNew(SPtButton)
		.Label(LOCTEXT("Quit", "Quit"))
		.Description(LOCTEXT("QuitDesc", "Closes the game. Shortcut: esc"))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->RequestQuitGame(); } });
	Root->AddFocusable(NewGame);
	Root->AddFocusable(Settings);
	Root->AddFocusable(Quit);

	return SNew(SBox).WidthOverride(360.0f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 14.0f)
		[
			PageTitle(LOCTEXT("MainMenu", "Main Menu"), HAlign_Center)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
		[
			// Why the last game ended or could not start (C9); hidden when there is nothing to say.
			SNew(STextBlock)
			.Visibility_Lambda([Weak]() { return Weak.IsValid() && !Weak->GetNotice().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
			.Text_Lambda([Weak]() { return Weak.IsValid() ? FText::FromString(Weak->GetNotice()) : FText::GetEmpty(); })
			.Font(PtMenuStyle::Body())
			.ColorAndOpacity(PtMenuStyle::Orange())
			.Justification(ETextJustify::Center)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[NewGame]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[Settings]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[Quit]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 14.0f, 0.0f, 0.0f)
		[
			SNew(SBox).MinDesiredHeight(20.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakRoot]() { const TSharedPtr<SPtMenuRoot> R = WeakRoot.Pin(); return R.IsValid() ? R->GetHighlightedDescription() : FText::GetEmpty(); })
				.Font(PtMenuStyle::Body())
				.ColorAndOpacity(PtMenuStyle::Dim())
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 26.0f, 0.0f, 0.0f)
		[
			Note(LOCTEXT("MainKeys", "Keys: n new game, esc quit, up and down and enter choose."))
		]
	];
}

TSharedRef<SWidget> UPtMenuWidget::BuildPause()
{
	const TWeakObjectPtr<UPtMenuSubsystem> Weak = Owner;
	const TWeakPtr<SPtMenuRoot> WeakRoot = Root;

	Root->SetOnEscape([Weak]() { if (Weak.IsValid()) { Weak->RequestResume(); } });

	const TSharedRef<SPtButton> Resume = SNew(SPtButton)
		.Label(LOCTEXT("Resume", "Resume"))
		.Description(LOCTEXT("ResumeDesc", "Back to the game. Shortcut: esc"))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->RequestResume(); } });
	const TSharedRef<SPtButton> Settings = SNew(SPtButton)
		.Label(LOCTEXT("Settings", "Settings"))
		.Description(LOCTEXT("SettingsDesc", "View and edit available settings."))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->NavigateTo(EPtMenuPage::Settings); } });
	const TSharedRef<SPtButton> ToMenu = SNew(SPtButton)
		.Label(LOCTEXT("QuitToMenu", "Quit to Main Menu"))
		.Description(LOCTEXT("QuitToMenuDesc", "Leave this game and return to the main menu."))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->RequestQuitToMenu(); } });
	const TSharedRef<SPtButton> Quit = SNew(SPtButton)
		.Label(LOCTEXT("QuitGame", "Quit Game"))
		.Description(LOCTEXT("QuitGameDesc", "Closes the game."))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->RequestQuitGame(); } });
	Root->AddFocusable(Resume);
	Root->AddFocusable(Settings);
	Root->AddFocusable(ToMenu);
	Root->AddFocusable(Quit);

	return SNew(SBox).WidthOverride(360.0f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 14.0f)
		[
			PageTitle(LOCTEXT("Paused", "Paused"), HAlign_Center)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[Resume]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[Settings]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[ToMenu]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)[Quit]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 14.0f, 0.0f, 0.0f)
		[
			SNew(SBox).MinDesiredHeight(20.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakRoot]() { const TSharedPtr<SPtMenuRoot> R = WeakRoot.Pin(); return R.IsValid() ? R->GetHighlightedDescription() : FText::GetEmpty(); })
				.Font(PtMenuStyle::Body())
				.ColorAndOpacity(PtMenuStyle::Dim())
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
			]
		]
	];
}

// ------------------------------------------------------------------------------------
// Game setup

TSharedRef<SWidget> UPtMenuWidget::BuildSetup()
{
	const TWeakObjectPtr<UPtMenuSubsystem> Weak = Owner;
	UPtMenuSubsystem* Menu = Owner.Get();
	check(Menu != nullptr);
	const FPtGameSetupModel& Model = Menu->GetSetupModel();
	UPtUserSettings* Settings = Menu->GetSettings();
	Root->SetOnEscape([Weak]() { if (Weak.IsValid()) { Weak->GoBack(); } });

	// Game type choices; the stored type may be one the server no longer offers.
	TArray<FString> Types = Model.GetGameTypes();
	if (Types.Num() == 0)
	{
		Types.Add(Settings->Gameplay.GameType);
	}
	TArray<FText> TypeTexts;
	for (const FString& Type : Types)
	{
		TypeTexts.Add(FPtGameSetupModel::DisplayGameType(Type));
	}
	const FString CurrentType = Types.Contains(Settings->Gameplay.GameType) ? Settings->Gameplay.GameType : Types[0];

	// Tables that fit the game type; without offers, nothing to choose.
	const TArray<FString> Tables = Model.GetTablesFor(CurrentType);
	TArray<FText> TableTexts;
	for (const FString& Table : Tables)
	{
		TableTexts.Add(FPtGameSetupModel::DisplayTable(Table));
	}
	if (TableTexts.Num() == 0)
	{
		TableTexts.Add(LOCTEXT("NoTable", "No table"));
	}

	const TSharedRef<SPtButton> Back = SNew(SPtButton)
		.Label(LOCTEXT("Back", "Back"))
		.Description(LOCTEXT("BackDesc", "Back to the main menu. Shortcut: esc"))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->GoBack(); } });

	const TSharedRef<SPtButton> Start = SNew(SPtButton)
		.Label(LOCTEXT("StartGame", "Start Game"))
		.Subtitle(LOCTEXT("StartGameDesc", "Enter the game with the currently selected settings"))
		.Bold(true)
		.Enabled_Lambda([Weak]() { FString Why; return Weak.IsValid() && Weak->CanStartGame(Why); })
		.OnClicked_Lambda([Weak]() { FString Why; if (Weak.IsValid()) { Weak->StartGame(Why); } });

	const TSharedRef<SPtChoice> GameType = SNew(SPtChoice)
		.Label(LOCTEXT("GameType", "Game Type"))
		.Options(TypeTexts)
		.Selected_Lambda([Weak, Types]() {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			return S != nullptr ? FMath::Max(0, Types.IndexOfByKey(S->Gameplay.GameType)) : 0;
		})
		.OnChanged_Lambda([Weak, Types](int32 Index) {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			if (S == nullptr || !Types.IsValidIndex(Index))
			{
				return;
			}
			S->Gameplay.GameType = Types[Index];
			// Keep the table if the new game fits it; otherwise the game type's default.
			const FPtGameSetupModel& M = Weak->GetSetupModel();
			const FString Resolved = M.ResolveTable(Types[Index], S->Gameplay.TableName);
			S->Gameplay.TableName = (Resolved == M.GetDefaultTable(Types[Index])) ? FString() : Resolved;
			Weak->SettingsChanged(false);
			Weak->RefreshPage();
		});

	const TSharedRef<SPtChoice> Table = SNew(SPtChoice)
		.Label(LOCTEXT("Table", "Table"))
		.Options(TableTexts)
		.Enabled(Tables.Num() > 1)
		.Selected_Lambda([Weak, Tables, CurrentType]() {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			return S != nullptr ? FMath::Max(0, Tables.IndexOfByKey(Weak->GetSetupModel().ResolveTable(CurrentType, S->Gameplay.TableName))) : 0;
		})
		.OnChanged_Lambda([Weak, Tables, CurrentType](int32 Index) {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			if (S == nullptr || !Tables.IsValidIndex(Index))
			{
				return;
			}
			const FPtGameSetupModel& M = Weak->GetSetupModel();
			S->Gameplay.TableName = (Tables[Index] == M.GetDefaultTable(CurrentType)) ? FString() : Tables[Index];
			Weak->SettingsChanged(false);
		});

	const TSharedRef<SPtToggle> Enforce = SNew(SPtToggle)
		.Label(LOCTEXT("EnforceRules", "Enforce Rules"))
		.IsChecked_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->Gameplay.bEnforceRules; })
		.OnChanged_Lambda([Weak](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Gameplay.bEnforceRules = bOn; Weak->SettingsChanged(false); } });
	const TSharedRef<SPtToggle> Physics3D = SNew(SPtToggle)
		.Label(LOCTEXT("ThreeD", "3D Physics"))
		.IsChecked_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->Gameplay.bThreeDimensional; })
		.OnChanged_Lambda([Weak](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Gameplay.bThreeDimensional = bOn; Weak->SettingsChanged(false); } });
	const TSharedRef<SPtToggle> CueCollision = SNew(SPtToggle)
		.Label(LOCTEXT("CueCollision", "Cue Collision"))
		.IsChecked_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->Gameplay.bCueCollision; })
		.OnChanged_Lambda([Weak](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Gameplay.bCueCollision = bOn; Weak->SettingsChanged(false); } });

	// Player names: two fields, "Player 1" and "Player 2" when left empty.
	TArray<FString> Names = Settings->Gameplay.Players;
	while (Names.Num() < 2)
	{
		Names.Add(Names.Num() == 0 ? TEXT("Player 1") : TEXT("Player 2"));
	}
	auto MakeNameBox = [Weak, &Names](int32 Index, const FText& Hint) -> TSharedRef<SEditableTextBox>
	{
		return SNew(SEditableTextBox)
			.Text(FText::FromString(Names[Index]))
			.HintText(Hint)
			.Font(PtMenuStyle::Body())
			.OnTextChanged_Lambda([Weak, Index](const FText& Text) {
				UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
				if (S == nullptr)
				{
					return;
				}
				while (S->Gameplay.Players.Num() < 2)
				{
					S->Gameplay.Players.Add(S->Gameplay.Players.Num() == 0 ? TEXT("Player 1") : TEXT("Player 2"));
				}
				S->Gameplay.Players[Index] = Text.ToString();
			})
			.OnTextCommitted_Lambda([Weak](const FText&, ETextCommit::Type) { if (Weak.IsValid()) { Weak->SettingsChanged(false); } });
	};
	const TSharedRef<SEditableTextBox> Name1 = MakeNameBox(0, LOCTEXT("Player1Hint", "Player 1"));
	const TSharedRef<SEditableTextBox> Name2 = MakeNameBox(1, LOCTEXT("Player2Hint", "Player 2"));

	Root->AddFocusable(Start);
	Root->AddFocusable(GameType);
	Root->AddFocusable(Table);
	Root->AddFocusable(Enforce);
	Root->AddFocusable(Physics3D);
	Root->AddFocusable(CueCollision);
	Root->AddFocusable(Name1);
	Root->AddFocusable(Name2);
	Root->AddFocusable(Back);

	const FText TableHint = Tables.Num() > 1
		? LOCTEXT("TableDesc", "Select the table you wish to play on. Only tables that fit the game type are offered.")
		: LOCTEXT("TableDescOne", "The table for this game type. Pool games need a table with pockets, carom games a table without.");

	return SNew(SBox).WidthOverride(820.0f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBox).WidthOverride(110.0f)[Back]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
		[
			PageTitle(LOCTEXT("NewGameTitle", "New Game"))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)[SectionTitle(LOCTEXT("Play", "Play"))]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(320.0f)[Start]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(14.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([Weak]() { FString Why; if (Weak.IsValid() && !Weak->CanStartGame(Why)) { return FText::FromString(Why); } return FText::GetEmpty(); })
				.Font(PtMenuStyle::Bold())
				.ColorAndOpacity(PtMenuStyle::Orange())
				.AutoWrapText(true)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 16.0f, 0.0f, 6.0f)[SectionTitle(LOCTEXT("GameOptions", "Game Options"))]
		+ SVerticalBox::Slot().AutoHeight()
		[
			InPanel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[RowWithText(GameType, LOCTEXT("GameTypeDesc", "Choose the type of pool or carom game to play."), 360.0f)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[RowWithText(Table, TableHint, 360.0f)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[RowWithText(Enforce, LOCTEXT("EnforceDesc", "Whether to enforce game rules or allow free play."), 360.0f)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[RowWithText(Physics3D, LOCTEXT("ThreeDDesc", "Simulate balls in three dimensions: elevated strikes launch the ball, airborne balls bounce off the table, and cushion contacts respect the nose height."), 360.0f)]
				+ SVerticalBox::Slot().AutoHeight()[RowWithText(CueCollision, LOCTEXT("CueDesc", "If selected, the cue stick respects cushion and ball geometry, which constrains the cue's possible orientations. If unselected, the cue stick ignores all geometry."), 360.0f)]
			)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)
		[
			InPanel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[SectionTitle(LOCTEXT("Players", "Players"))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					Note(LOCTEXT("PlayersDesc", "Two players, as pooltool's default game. Names can be edited before the start; an empty name becomes Player 1 or Player 2."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)[SNew(STextBlock).Text(LOCTEXT("Player1", "Player 1")).Font(PtMenuStyle::Body()).ColorAndOpacity(PtMenuStyle::Text())]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(200.0f)[Name1]]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(24.0f, 0.0f, 8.0f, 0.0f)[SNew(STextBlock).Text(LOCTEXT("Player2", "Player 2")).Font(PtMenuStyle::Body()).ColorAndOpacity(PtMenuStyle::Text())]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(200.0f)[Name2]]
				]
			)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 14.0f, 0.0f, 0.0f)
		[
			Note(LOCTEXT("SetupKeys", "Keys: up and down move, enter or space switches, left and right change a choice, esc goes back."))
		]
	];
}

// ------------------------------------------------------------------------------------
// Settings

TSharedRef<SWidget> UPtMenuWidget::BuildSettings()
{
	const TWeakObjectPtr<UPtMenuSubsystem> Weak = Owner;
	UPtMenuSubsystem* Menu = Owner.Get();
	check(Menu != nullptr);
	UPtUserSettings* Settings = Menu->GetSettings();
	Root->SetOnEscape([Weak]() { if (Weak.IsValid()) { Weak->GoBack(); } });

	constexpr float RowWidth = 380.0f;
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);

	// Row makers. Each adds the row to the focus list and to the list with its description.
	auto Section = [&List](const FText& Title)
	{
		List->AddSlot().AutoHeight().Padding(0.0f, 14.0f, 0.0f, 4.0f)[SectionTitle(Title)];
	};
	auto AddRow = [this, &List](const TSharedRef<SPtRow>& Row, const FText& Text)
	{
		Root->AddFocusable(Row);
		List->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[RowWithText(Row, Text, RowWidth)];
	};
	// A graphics or scene toggle backed by a bool member of the settings.
	auto Toggle = [&](const FText& Label, const FText& Text, bool UPtUserSettings::*Member)
	{
		AddRow(SNew(SPtToggle)
			.Label(Label)
			.IsChecked_Lambda([Weak, Member]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->*Member; })
			.OnChanged_Lambda([Weak, Member](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->*Member = bOn; Weak->SettingsChanged(true); } }),
			Text);
	};

	// -- Graphics ------------------------------------------------------------------------
	Section(LOCTEXT("Graphics", "Graphics"));
	AddRow(SNew(SPtChoice)
		.Label(LOCTEXT("Quality", "Quality"))
		.Options(Texts({TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic"), TEXT("Cinematic")}))
		.Selected_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr ? S->Graphics.Quality : 0; })
		.OnChanged_Lambda([Weak](int32 Index) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Graphics.Quality = Index; Weak->SettingsChanged(true); } }),
		LOCTEXT("QualityDesc", "Overall rendering quality: the engine's scalability level for shadows, shading, textures and effects."));

	const TArray<int32> Fps = FrameRateChoices(Settings->Graphics.MaxFps);
	AddRow(SNew(SPtChoice)
		.Label(LOCTEXT("FrameRate", "Frame Rate"))
		.Options(FrameRateTexts(Fps))
		.Selected_Lambda([Weak, Fps]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr ? FMath::Max(0, Fps.IndexOfByKey(S->Graphics.MaxFps)) : 0; })
		.OnChanged_Lambda([Weak, Fps](int32 Index) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Graphics.MaxFps = Fps[Index]; Weak->SettingsChanged(true); } }),
		LOCTEXT("FrameRateDesc", "Target frames per second when the application window is active. Values below 5 become 5."));

	const TArray<int32> InactiveFps = FrameRateChoices(Settings->Graphics.InactiveFps);
	AddRow(SNew(SPtChoice)
		.Label(LOCTEXT("InactiveFrameRate", "Inactive Frame Rate"))
		.Options(FrameRateTexts(InactiveFps))
		.Selected_Lambda([Weak, InactiveFps]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr ? FMath::Max(0, InactiveFps.IndexOfByKey(S->Graphics.InactiveFps)) : 0; })
		.OnChanged_Lambda([Weak, InactiveFps](int32 Index) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Graphics.InactiveFps = InactiveFps[Index]; Weak->SettingsChanged(true); } }),
		LOCTEXT("InactiveFrameRateDesc", "Target frames per second while the window is in the background."));

	AddRow(SNew(SPtChoice)
		.Label(LOCTEXT("WindowMode", "Window Mode"))
		.Options(Texts({TEXT("Windowed"), TEXT("Borderless"), TEXT("Fullscreen")}))
		.Selected_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr ? IndexOfWindowMode(S->GetFullscreenMode()) : 0; })
		.OnChanged_Lambda([Weak](int32 Index) {
			if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr)
			{
				S->SetFullscreenMode(WindowModeAt(Index));
				Weak->DisplayChanged();
			}
		}),
		LOCTEXT("WindowModeDesc", "Windowed, a borderless window of the screen's size, or exclusive fullscreen."));

	AddRow(SNew(SPtToggle)
		.Label(LOCTEXT("VSync", "Vertical Sync"))
		.IsChecked_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->IsVSyncEnabled(); })
		.OnChanged_Lambda([Weak](bool bOn) {
			if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr)
			{
				S->SetVSyncEnabled(bOn);
				Weak->DisplayChanged();
			}
		}),
		LOCTEXT("VSyncDesc", "Wait for the screen's refresh before showing a frame: no tearing, a little more delay."));

	// -- Scene (pooltool's graphics settings) ----------------------------------------------
	Section(LOCTEXT("Scene", "Scene"));
	AddRow(SNew(SPtToggle)
		.Label(LOCTEXT("Room", "Room"))
		.IsChecked_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->Graphics.bRoom; })
		.OnChanged_Lambda([Weak](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Graphics.bRoom = bOn; Weak->SettingsChanged(true); } }),
		LOCTEXT("RoomDesc", "Whether to render the room around the table or not."));
	Toggle(LOCTEXT("Floor", "Floor"), LOCTEXT("FloorDesc", "Whether to render the floor or not."), &UPtUserSettings::bFloor);
	Toggle(LOCTEXT("TableToggle", "Table"), LOCTEXT("TableToggleDesc", "Whether to render the table or not. Off draws the bare playing surface where the table offers it."), &UPtUserSettings::bTable);
	AddRow(SNew(SPtToggle)
		.Label(LOCTEXT("EnvShadows", "Environment Shadows"))
		.IsChecked_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->Graphics.bShadows; })
		.OnChanged_Lambda([Weak](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Graphics.bShadows = bOn; Weak->SettingsChanged(true); } }),
		LOCTEXT("EnvShadowsDesc", "Whether to render shadows. Off sets the engine's shadow quality to its lowest level."));
	Toggle(LOCTEXT("AdvancedShader", "Advanced Shader"), LOCTEXT("AdvancedShaderDesc", "Whether to use the full materials. Uncheck for the simplest material level, a cartoony look."), &UPtUserSettings::bAdvancedShader);
	Toggle(LOCTEXT("Lighting", "Lighting"), LOCTEXT("LightingDesc", "Whether to render scene lighting. When disabled, uses flat shading."), &UPtUserSettings::bLighting);
	Toggle(LOCTEXT("Pbr", "Physically-Based Rendering"), LOCTEXT("PbrDesc", "Use physically based materials for more realistic lighting and surface appearance: picks the high material quality level."), &UPtUserSettings::bPhysicallyBased);

	// -- Carom tables (C3's style presets) ---------------------------------------------------
	Section(LOCTEXT("CaromTables", "Carom Tables"));
	TArray<FName> Styles;
	TArray<FText> StyleTexts;
	TArray<FName> Cloths;
	if (const UWorld* World = Menu->GetWorld())
	{
		if (const UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>())
		{
			Styles = Tables->GetCaromStyles();
			Cloths = Tables->GetCaromCloths();
			for (const FName& Style : Styles)
			{
				const FString Display = Tables->GetCaromStyleDisplayName(Style);
				StyleTexts.Add(FText::FromString(Display.IsEmpty() ? Style.ToString() : Display));
			}
		}
	}
	if (Styles.Num() == 0)
	{
		Styles.Add(FName(TEXT("Default")));
		StyleTexts.Add(FText::FromName(Styles[0]));
	}
	// Index 0 of the cloth choice is the style's own cloth (an empty setting).
	TArray<FText> ClothTexts = {LOCTEXT("ClothOfStyle", "As the style")};
	for (const FName& Cloth : Cloths)
	{
		ClothTexts.Add(FText::FromString(Cloth.ToString().Left(1).ToUpper() + Cloth.ToString().Mid(1)));
	}
	AddRow(SNew(SPtChoice)
		.Label(LOCTEXT("TableStyle", "Table Style"))
		.Options(StyleTexts)
		.Selected_Lambda([Weak, Styles]() {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			return S != nullptr && !S->Graphics.CaromTableStyle.IsEmpty() ? FMath::Max(0, Styles.IndexOfByKey(FName(*S->Graphics.CaromTableStyle))) : 0;
		})
		.OnChanged_Lambda([Weak, Styles](int32 Index) {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			if (S == nullptr || !Styles.IsValidIndex(Index))
			{
				return;
			}
			S->Graphics.CaromTableStyle = Index == 0 ? FString() : Styles[Index].ToString();
			if (UWorld* World = Weak->GetWorld())
			{
				if (UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>())
				{
					S->ApplyCaromLook(*Tables);
				}
			}
			Weak->SettingsChanged(false);
		}),
		LOCTEXT("TableStyleDesc", "The look of the carom table: rail and apron profile, legs and materials. Applies at once."));
	AddRow(SNew(SPtChoice)
		.Label(LOCTEXT("ClothColour", "Cloth Colour"))
		.Options(ClothTexts)
		.Selected_Lambda([Weak, Cloths]() {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			return S != nullptr && !S->CaromCloth.IsEmpty() ? Cloths.IndexOfByKey(S->GetCaromClothName()) + 1 : 0;
		})
		.OnChanged_Lambda([Weak, Cloths](int32 Index) {
			UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr;
			if (S == nullptr || Index < 0 || Index > Cloths.Num())
			{
				return;
			}
			S->CaromCloth = Index == 0 ? FString() : Cloths[Index - 1].ToString();
			if (UWorld* World = Weak->GetWorld())
			{
				if (UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>())
				{
					S->ApplyCaromLook(*Tables);
				}
			}
			Weak->SettingsChanged(false);
		}),
		LOCTEXT("ClothColourDesc", "The cloth of the carom tables; \"As the style\" keeps each style's own cloth. Applies at once."));

	// -- Audio (D3's settings, Audio/PtAudioSettings.h; kept beside UPtUserSettings) -------------
	Section(LOCTEXT("Audio", "Audio"));
	AddRow(SNew(SPtToggle)
		.Label(LOCTEXT("Sounds", "Sounds"))
		.IsChecked_Lambda([]() { return PtAudio::IsEnabled(); })
		.OnChanged_Lambda([Weak](bool bOn) { PtAudio::SetEnabled(bOn, Weak.IsValid() && Weak->ShouldSaveSettings()); }),
		LOCTEXT("SoundsDesc", "Whether to play the sounds of a shot: the strike, the balls, cushions and pockets, and the rolling. Applies at once."));
	AddRow(SNew(SPtSlider)
		.Label(LOCTEXT("MasterVolume", "Master Volume"))
		.Value_Lambda([]() { return PtAudio::GetMasterVolume(); })
		.Enabled_Lambda([]() { return PtAudio::IsEnabled(); })
		.OnChanged_Lambda([Weak](float Volume) { PtAudio::SetMasterVolume(Volume, Weak.IsValid() && Weak->ShouldSaveSettings()); }),
		LOCTEXT("MasterVolumeDesc", "The loudness of every sound, 0 to 100 percent. Left and right change it by 5 percent; click or drag on the bar. Applies at once."));

	// -- HUD -----------------------------------------------------------------------------------
	Section(LOCTEXT("Hud", "HUD"));
	AddRow(SNew(SPtToggle)
		.Label(LOCTEXT("HudElements", "HUD Elements"))
		.IsChecked_Lambda([Weak]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->IsAnyHudElementShown(); })
		.OnChanged_Lambda([Weak](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->SetAllHudElements(bOn); Weak->SettingsChanged(false); } }),
		LOCTEXT("HudElementsDesc", "Show heads-up display elements like english indicator, power gauge, and stroke jack. The switches below choose each one."));
	auto HudToggle = [&](const FText& Label, const FText& Text, bool FPtHudElements::*Member)
	{
		AddRow(SNew(SPtToggle)
			.Label(Label)
			.IsChecked_Lambda([Weak, Member]() { UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr; return S != nullptr && S->Hud.*Member; })
			.OnChanged_Lambda([Weak, Member](bool bOn) { if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr) { S->Hud.*Member = bOn; Weak->SettingsChanged(false); } }),
			Text);
	};
	HudToggle(LOCTEXT("HudEnglish", "English Indicator"), LOCTEXT("HudEnglishDesc", "The contact point on the cue ball."), &FPtHudElements::bEnglish);
	HudToggle(LOCTEXT("HudJack", "Stroke Jack"), LOCTEXT("HudJackDesc", "The cue elevation and stroke."), &FPtHudElements::bJack);
	HudToggle(LOCTEXT("HudPower", "Power Gauge"), LOCTEXT("HudPowerDesc", "The strength of the shot."), &FPtHudElements::bPower);
	HudToggle(LOCTEXT("HudStats", "Player Stats"), LOCTEXT("HudStatsDesc", "Player names, scores and the player to move."), &FPtHudElements::bPlayerStats);
	HudToggle(LOCTEXT("HudHelp", "Help"), LOCTEXT("HudHelpDesc", "The key help."), &FPtHudElements::bHelp);
	HudToggle(LOCTEXT("HudLog", "Shot Log"), LOCTEXT("HudLogDesc", "The messages about each shot."), &FPtHudElements::bLog);
	HudToggle(LOCTEXT("HudLogo", "Logo"), LOCTEXT("HudLogoDesc", "The logo in the corner."), &FPtHudElements::bLogo);

	const TSharedRef<SPtButton> Reset = SNew(SPtButton)
		.Label(LOCTEXT("ResetDefaults", "Reset to Defaults"))
		.Description(LOCTEXT("ResetDefaultsDesc", "Set the graphics, scene, audio and HUD settings back to their defaults."))
		.OnClicked_Lambda([Weak]() {
			if (UPtUserSettings* S = Weak.IsValid() ? Weak->GetSettings() : nullptr)
			{
				S->ResetPoolToolDefaults();
				PtAudio::SetEnabled(true, false);
				PtAudio::SetMasterVolume(PtAudio::DefaultMasterVolume, Weak->ShouldSaveSettings());
				Weak->SettingsChanged(true);
				Weak->RefreshPage();
			}
		});
	Root->AddFocusable(Reset);
	List->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, 14.0f, 0.0f, 0.0f)[SNew(SBox).WidthOverride(RowWidth)[Reset]];

	const TSharedRef<SPtButton> Back = SNew(SPtButton)
		.Label(LOCTEXT("Back", "Back"))
		.Description(LOCTEXT("BackDesc", "Back to the main menu. Shortcut: esc"))
		.OnClicked_Lambda([Weak]() { if (Weak.IsValid()) { Weak->GoBack(); } });
	Root->AddFocusable(Back);

	TSharedPtr<SScrollBox> Scroll;
	const TSharedRef<SWidget> Content = SNew(SBox).WidthOverride(1000.0f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBox).WidthOverride(110.0f)[Back]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			PageTitle(LOCTEXT("SettingsTitle", "Settings"))
		]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			SAssignNew(Scroll, SScrollBox)
			.Orientation(Orient_Vertical)
			+ SScrollBox::Slot()
			[
				InPanel(List)
			]
		]
	];
	Root->SetScrollBox(Scroll);
	return Content;
}

#undef LOCTEXT_NAMESPACE
