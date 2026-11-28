// Owner: C6 (HUD). See PtHudWidget.h.

#include "HUD/PtHudWidget.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "HUD/PtHudSlate.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// Layout in Slate units: the mockup is drawn for 1080p at 13 px text.
	constexpr float ColumnWidth = 250.0f;
	constexpr float Margin = 14.0f;
	constexpr float Gap = 8.0f;
	constexpr int32 FontSize = 10;

	FSlateFontInfo Font(bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FontSize);
	}

	const FSlateBrush* PanelBrush()
	{
		static const FSlateRoundedBoxBrush Brush(PtHudStyle::Panel(), 6.0f, PtHudStyle::PanelLine(), 1.0f);
		return &Brush;
	}

	const FSlateBrush* KeyCapBrush()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor::FromSRGBColor(FColor(30, 38, 50)), 3.0f,
			PtHudStyle::PanelLine(), 1.0f);
		return &Brush;
	}

	const FSlateBrush* TagBrush(const FLinearColor& Outline)
	{
		static FSlateRoundedBoxBrush Brush(FLinearColor(0, 0, 0, 0), 3.0f, FLinearColor::White, 1.0f);
		Brush.OutlineSettings.Color = FSlateColor(Outline);
		return &Brush;
	}

	const FSlateBrush* LineBrush()
	{
		static const FSlateColorBrush Brush(PtHudStyle::PanelLine());
		return &Brush;
	}

	TSharedRef<SWidget> Txt(const FString& Text, const FLinearColor& Color, bool bBold = false, bool bWrap = false)
	{
		return SNew(STextBlock)
			.Text(FText::FromString(Text))
			.Font(Font(bBold))
			.ColorAndOpacity(FSlateColor(Color))
			.AutoWrapText(bWrap);
	}

	TSharedRef<SWidget> KeyCap(const FString& Text)
	{
		return SNew(SBorder)
			.BorderImage(KeyCapBrush())
			.Padding(FMargin(5.0f, 0.0f))
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
					.Text(FText::FromString(Text))
					.Font(Font())
					.ColorAndOpacity(FSlateColor(PtHudStyle::Text()))
			];
	}

	/** Words and key caps (`like this`) on lines that wrap at the allotted width. */
	TSharedRef<SWidget> RichLine(const FString& Text, const FLinearColor& Color, bool bWrap = false, bool bBold = false)
	{
		TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).UseAllottedSize(true);
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		TArray<FString> Parts;
		TArray<bool> Caps;
		PtHud::SplitKeyCaps(Text, Parts, Caps);
		for (int32 i = 0; i < Parts.Num(); ++i)
		{
			if (Caps[i])
			{
				const FMargin Pad(0.0f, 1.0f, 4.0f, 1.0f);
				if (bWrap)
				{
					Wrap->AddSlot().Padding(Pad).VAlign(VAlign_Center)[KeyCap(Parts[i])];
				}
				else
				{
					Row->AddSlot().AutoWidth().Padding(Pad).VAlign(VAlign_Center)[KeyCap(Parts[i])];
				}
				continue;
			}
			TArray<FString> Words;
			Parts[i].ParseIntoArray(Words, TEXT(" "), true);
			for (int32 w = 0; w < Words.Num(); ++w)
			{
				// The gap after a word (and before a key cap) is the slot padding.
				const FMargin Pad(0.0f, 0.0f, 4.0f, 0.0f);
				if (bWrap)
				{
					Wrap->AddSlot().Padding(Pad)[Txt(Words[w], Color, bBold)];
				}
				else
				{
					Row->AddSlot().AutoWidth().Padding(Pad)[Txt(Words[w], Color, bBold)];
				}
			}
		}
		if (bWrap)
		{
			return Wrap;
		}
		return Row;
	}

	TSharedRef<SWidget> Panel(TSharedRef<SWidget> Content)
	{
		return SNew(SBorder).BorderImage(PanelBrush()).Padding(FMargin(10.0f, 8.0f))[Content];
	}

	TAttribute<EVisibility> ShowIf(TFunction<bool()> Condition)
	{
		return TAttribute<EVisibility>::CreateLambda([Condition]()
			{
				return Condition() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			});
	}
}

void UPtHudWidget::Init(TSharedRef<FPtHudModel> InModel)
{
	Model = InModel;
}

void UPtHudWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	PlayersBox.Reset();
	LogBox.Reset();
	MessageBox.Reset();
	BallInHandTextBox.Reset();
	BallInHandPanel.Reset();
	FpsText.Reset();
	LogLineWidgets.Reset();
	LogLineAdded.Reset();
	BuiltPlayersRevision = -1;
	BuiltLogRevision = -1;
	bBuiltMessage = false;
}

TSharedRef<SWidget> UPtHudWidget::RebuildWidget()
{
	if (!Model.IsValid())
	{
		Model = MakeShared<FPtHudModel>();
	}
	const TSharedRef<FPtHudModel> M = Model.ToSharedRef();

	// Top left: the reminder that help exists.
	TSharedRef<SWidget> HelpHint = SNew(SBox)
		.Visibility(ShowIf([M]() { return M->ShowHelpHint(); }))
		[
			RichLine(TEXT("Press `h` to toggle help"), PtHudStyle::Dim())
		];

	// Top centre: the message.
	SAssignNew(MessageBox, SBox);
	TSharedRef<SWidget> Banner = SNew(SBox)
		.Visibility(ShowIf([M]() { return M->ShowMessage(); }))
		[
			Panel(MessageBox.ToSharedRef())
		];

	// Left: the help overlay.
	TSharedRef<SVerticalBox> HelpRows = SNew(SVerticalBox);
	bool bFirst = true;
	for (const FPtHudHelpSection& Section : PtHud::HelpSections())
	{
		HelpRows->AddSlot().AutoHeight().Padding(FMargin(0.0f, bFirst ? 0.0f : 8.0f, 0.0f, 0.0f))
			[Txt(Section.Title, PtHudStyle::Text(), true)];
		bFirst = false;
		for (const FPtHudHelpRow& Row : Section.Rows)
		{
			TSharedRef<SWrapBox> Line = SNew(SWrapBox).UseAllottedSize(true);
			TArray<FString> Words;
			Row.Action.ParseIntoArray(Words, TEXT(" "), true);
			for (const FString& Word : Words)
			{
				Line->AddSlot().Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))[Txt(Word, PtHudStyle::Text())];
			}
			Line->AddSlot().Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))[Txt(TEXT("–"), PtHudStyle::Dim())];
			Line->AddSlot().Padding(FMargin(0.0f, 1.0f, 4.0f, 1.0f)).VAlign(VAlign_Center)[KeyCap(Row.Keys)];
			HelpRows->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))[Line];
			if (!Row.Note.IsEmpty())
			{
				HelpRows->AddSlot().AutoHeight().Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
					[Txt(Row.Note, PtHudStyle::Dim(), false, true)];
			}
		}
	}
	TSharedRef<SWidget> Help = SNew(SBox)
		.WidthOverride(430.0f)
		.Visibility(ShowIf([M]() { return M->ShowHelpOverlay(); }))
		[
			Panel(HelpRows)
		];

	// Right column: stats, ball in hand, english, jack, power.
	SAssignNew(PlayersBox, SVerticalBox);
	TSharedRef<SWidget> Stats = SNew(SBox)
		.Visibility(ShowIf([M]() { return M->ShowPlayerStats(); }))
		[
			Panel(PlayersBox.ToSharedRef())
		];

	SAssignNew(BallInHandTextBox, SBox);
	SAssignNew(BallInHandPanel, SBox)
		.Visibility(ShowIf([M]() { return M->ShowBallInHand(); }))
		[
			Panel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SPtHudIcon).Icon(EPtHudIcon::Warning).Color(PtHudStyle::Orange())
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						Txt(TEXT("BALL IN HAND"), PtHudStyle::Orange(), true)
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
				[
					BallInHandTextBox.ToSharedRef()
				])
		];

	TSharedRef<SWidget> English = SNew(SBox)
		.Visibility(ShowIf([M]() { return M->ShowEnglish(); }))
		[
			Panel(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
				[
					SNew(SPtEnglishDial)
						.A_Lambda([M]() { return static_cast<float>(M->Stroke.A); })
						.B_Lambda([M]() { return static_cast<float>(M->Stroke.B); })
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("English"), PtHudStyle::Text(), true)]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock)
							.Text_Lambda([M]() { return FText::FromString(PtHud::FormatEnglish(M->Stroke.A, M->Stroke.B)); })
							.Font(Font())
							.ColorAndOpacity(FSlateColor(PtHudStyle::Text()))
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						Txt(TEXT("a = side, b = height; tip outline dashed"), PtHudStyle::Dim(), false, true)
					]
					+ SVerticalBox::Slot().AutoHeight()[RichLine(TEXT("hold `e` + mouse"), PtHudStyle::Dim(), true)]
				])
		];

	TSharedRef<SWidget> Jack = SNew(SBox)
		.Visibility(ShowIf([M]() { return M->ShowJack(); }))
		[
			Panel(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 10.0f, 0.0f))
				[
					SNew(SPtJackDial).ThetaDegrees_Lambda([M]() { return static_cast<float>(M->Stroke.ThetaDegrees); })
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("Jack"), PtHudStyle::Text(), true)]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock)
							.Text_Lambda([M]() { return FText::FromString(PtHud::FormatJack(M->Stroke.ThetaDegrees)); })
							.Font(Font())
							.ColorAndOpacity(FSlateColor(PtHudStyle::Text()))
					]
					+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("cue elevation"), PtHudStyle::Dim())]
					+ SVerticalBox::Slot().AutoHeight()[RichLine(TEXT("hold `b` + mouse"), PtHudStyle::Dim(), true)]
				])
		];

	TSharedRef<SWidget> Power = SNew(SBox)
		.Visibility(ShowIf([M]() { return M->ShowPower(); }))
		[
			Panel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f)[Txt(TEXT("Power"), PtHudStyle::Text(), true)]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(STextBlock)
							.Text_Lambda([M]() { return FText::FromString(PtHud::FormatPower(M->Stroke.V0)); })
							.Font(Font())
							.ColorAndOpacity(FSlateColor(PtHudStyle::Text()))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 6.0f))
				[
					SNew(SPtPowerBar).Fraction_Lambda([M]() { return PtHud::PowerFraction(M->Stroke.V0); })
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[Txt(TEXT("0.05"), PtHudStyle::Dim())]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Center)
					[
						RichLine(TEXT("hold `x` + mouse"), PtHudStyle::Dim())
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						Txt(FString::Printf(TEXT("%.2f"), PtHud::PowerBarMax), PtHudStyle::Dim())
					]
				])
		];

	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, Gap))[Stats]
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, Gap))[BallInHandPanel.ToSharedRef()]
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, Gap))[English]
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, Gap))[Jack]
		+ SVerticalBox::Slot().AutoHeight()[Power];

	// Bottom left: the log.
	SAssignNew(LogBox, SVerticalBox);
	TSharedRef<SWidget> Log = SNew(SBox)
		.WidthOverride(520.0f)
		.Visibility(ShowIf([M]() { return M->ShowLog(); }))
		[
			Panel(LogBox.ToSharedRef())
		];

	// Bottom right: the logo and the frame rate.
	SAssignNew(FpsText, STextBlock)
		.Font(Font())
		.ColorAndOpacity(FSlateColor(PtHudStyle::Dim()))
		.Justification(ETextJustify::Right)
		.Text(FText::FromString(TEXT("")));
	TSharedRef<SWidget> Logo = SNew(SVerticalBox)
		.Visibility(ShowIf([M]() { return M->ShowLogo(); }))
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[Txt(TEXT("pooltool"), PtHudStyle::Dim())]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[FpsText.ToSharedRef()];

	TSharedRef<SWidget> Root = SNew(SOverlay)
		.Visibility(EVisibility::HitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(Margin, 12.0f, 0.0f, 0.0f))[HelpHint]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(0.0f, Margin, 0.0f, 0.0f))[Banner]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(Margin, 40.0f, 0.0f, 0.0f))[Help]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.0f, 12.0f, Margin, 0.0f))
		[
			SNew(SBox).WidthOverride(ColumnWidth)[Column]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(Margin, 0.0f, 0.0f, 12.0f))[Log]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.0f, 0.0f, Margin, 12.0f))[Logo];

	Refresh();
	return Root;
}

void UPtHudWidget::Refresh()
{
	if (!Model.IsValid() || !PlayersBox.IsValid())
	{
		return;
	}
	if (BuiltPlayersRevision != Model->PlayersRevision)
	{
		RebuildPlayers();
		RebuildBallInHandText();
		BuiltPlayersRevision = Model->PlayersRevision;
	}
	if (BuiltLogRevision != Model->LogRevision)
	{
		RebuildLog();
		BuiltLogRevision = Model->LogRevision;
	}
	if (!bBuiltMessage || BuiltMessage != Model->Message)
	{
		RebuildMessage();
		BuiltMessage = Model->Message;
		bBuiltMessage = true;
	}
}

void UPtHudWidget::RebuildPlayers()
{
	PlayersBox->ClearChildren();
	for (const FPtHudPlayerRow& Row : Model->Players)
	{
		const FLinearColor Color = Row.bActive ? PtHudStyle::Blue() : PtHudStyle::Dim();
		TSharedRef<SWidget> Marker = Row.bActive
			? StaticCastSharedRef<SWidget>(SNew(SPtHudIcon).Icon(EPtHudIcon::Active).Color(Color))
			: StaticCastSharedRef<SWidget>(SNew(SSpacer).Size(FVector2D(10.0, 12.0)));
		PlayersBox->AddSlot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))[Marker]
			+ SHorizontalBox::Slot().FillWidth(1.0f)[Txt(Row.Name, Color, Row.bActive)]
			+ SHorizontalBox::Slot().AutoWidth()[Txt(Row.Score, Color, Row.bActive)]
		];
	}
	PlayersBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
	[
		SNew(SBorder).BorderImage(LineBrush()).Padding(FMargin(0.0f, 1.0f, 0.0f, 0.0f))
	];
	PlayersBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
		[Txt(Model->StatsLine, PtHudStyle::Dim(), false, true)];
	for (const FPtHudPlayerRow& Row : Model->Players)
	{
		if (!Row.bActive)
		{
			continue;
		}
		PlayersBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
			[
				SNew(SBorder).BorderImage(TagBrush(PtHudStyle::Blue())).Padding(FMargin(6.0f, 0.0f))
				[
					Txt(TEXT("active"), PtHudStyle::Blue())
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				Txt(FString::Printf(TEXT("%s to play"), *Row.Name), PtHudStyle::Dim())
			]
		];
		break;
	}
}

void UPtHudWidget::RebuildBallInHandText()
{
	FString Option = Model->BallInHandText;
	if (Option.IsEmpty())
	{
		Option = TEXT("Place the cue ball on the table.");
	}
	BallInHandTextBox->SetContent(RichLine(Option + TEXT(" Hold `g` to move the cue ball."), PtHudStyle::Dim(), true));
}

void UPtHudWidget::RebuildLog()
{
	LogBox->ClearChildren();
	LogLineWidgets.Reset();
	LogLineAdded.Reset();
	for (const FPtHudLogLine& Entry : Model->Log)
	{
		FLinearColor Color = PtHudStyle::Violet();
		if (Entry.Kind == EPtHudLogKind::Ok)
		{
			Color = PtHudStyle::Blue();
		}
		else if (Entry.Kind == EPtHudLogKind::Foul)
		{
			Color = PtHudStyle::Orange();
		}
		TSharedRef<SWidget> Line = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
			[
				SNew(SBox).MinDesiredWidth(8.0f)[Txt(PtHud::LogSymbol(Entry.Kind), Color, true)]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
			[
				Txt(PtHud::LogTag(Entry.Kind), PtHudStyle::Dim())
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)[Txt(Entry.Text, Color, false, true)];
		LogBox->AddSlot().AutoHeight()[Line];
		LogLineWidgets.Add(Line);
		LogLineAdded.Add(Entry.AddedSeconds);
	}
}

void UPtHudWidget::RebuildMessage()
{
	MessageBox->SetContent(RichLine(Model->Message, PtHudStyle::Text()));
}

void UPtHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!Model.IsValid())
	{
		return;
	}
	Refresh();

	const double Now = FPlatformTime::Seconds();

	// The newest log lines fade in.
	for (int32 i = 0; i < LogLineWidgets.Num(); ++i)
	{
		const double Age = Now - LogLineAdded[i];
		LogLineWidgets[i]->SetRenderOpacity(static_cast<float>(FMath::Clamp(Age / PtHud::LogFadeSeconds, 0.0, 1.0)));
	}

	// The ball-in-hand panel glows slowly (0.7 to 1, one second each way).
	if (BallInHandPanel.IsValid())
	{
		const double Phase = FMath::Fmod(Now, 2.0);
		const double Wave = Phase < 1.0 ? Phase : 2.0 - Phase;
		BallInHandPanel->SetRenderOpacity(static_cast<float>(0.7 + 0.3 * Wave));
	}

	if (InDeltaTime > KINDA_SMALL_NUMBER)
	{
		const float Instant = 1.0f / InDeltaTime;
		Fps = Fps <= 0.0f ? Instant : FMath::Lerp(Fps, Instant, 0.05f);
	}
	if (FpsText.IsValid() && Model->ShowLogo())
	{
		FpsText->SetText(FText::FromString(FString::Printf(TEXT("%d fps"), FMath::RoundToInt(Fps))));
	}
}
