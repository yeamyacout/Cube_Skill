// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/CS_UIFantasy.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ContentWidget.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Widget.h"
#include "Engine/Font.h"
#include "Styling/CoreStyle.h"

DEFINE_LOG_CATEGORY(LogCSUI);

namespace
{
	/** 约定字体路径：导入字体资产后放到这两个路径即可自动生效 */
	const TCHAR* TitleFontPath = TEXT("/Game/UI/Theme/F_CS_Title.F_CS_Title");
	const TCHAR* BodyFontPath = TEXT("/Game/UI/Theme/F_CS_Body.F_CS_Body");

	/** 主菜单按钮的下限尺寸：字号变大后按钮必须跟着撑开，否则文字会溢出 */
	constexpr float MenuButtonMinWidth = 640.f;
	constexpr float MenuButtonMinHeight = 140.f;

	/**
	 * 递归给按钮里的所有文字统一字体/颜色
	 *
	 * WBP 的按钮文字可能嵌在 Border/Overlay 里，而且个别按钮（例如「最终试炼」）
	 * 在蓝图里单独染过色；只改第一段会漏掉，表现就是按钮排里夹着一个异色字。
	 */
	void SkinLabelTexts(UWidget* Root, int32 FontSize)
	{
		if (!Root)
		{
			return;
		}

		if (UTextBlock* Text = Cast<UTextBlock>(Root))
		{
			Text->SetFont(CS::UI::MakeFont(FontSize, /*bTitle=*/false, /*bOutline=*/true));
			Text->SetColorAndOpacity(FSlateColor(CS::UI::Gold()));
			Text->SetJustification(ETextJustify::Center);
			return;
		}

		if (UPanelWidget* Panel = Cast<UPanelWidget>(Root))
		{
			const int32 Count = Panel->GetChildrenCount();
			for (int32 Index = 0; Index < Count; ++Index)
			{
				SkinLabelTexts(Panel->GetChildAt(Index), FontSize);
			}
			return;
		}

		if (UContentWidget* Content = Cast<UContentWidget>(Root))
		{
			SkinLabelTexts(Content->GetContent(), FontSize);
		}
	}

	/** 把按钮内部所有 SizeBox 的固定尺寸抬到下限，按钮才会真的变高变宽 */
	void EnlargeSizeBoxes(UWidget* Root, float MinWidth, float MinHeight)
	{
		if (!Root)
		{
			return;
		}

		if (USizeBox* Size = Cast<USizeBox>(Root))
		{
			if (Size->GetWidthOverride() > 0.f)
			{
				if (Size->GetWidthOverride() < MinWidth)
				{
					Size->SetWidthOverride(MinWidth);
				}
			}
			else
			{
				Size->SetMinDesiredWidth(MinWidth);
			}

			if (Size->GetHeightOverride() > 0.f)
			{
				if (Size->GetHeightOverride() < MinHeight)
				{
					Size->SetHeightOverride(MinHeight);
				}
			}
			else
			{
				Size->SetMinDesiredHeight(MinHeight);
			}
		}

		if (UPanelWidget* Panel = Cast<UPanelWidget>(Root))
		{
			const int32 Count = Panel->GetChildrenCount();
			for (int32 Index = 0; Index < Count; ++Index)
			{
				EnlargeSizeBoxes(Panel->GetChildAt(Index), MinWidth, MinHeight);
			}
		}
		else if (UContentWidget* Content = Cast<UContentWidget>(Root))
		{
			EnlargeSizeBoxes(Content->GetContent(), MinWidth, MinHeight);
		}
	}
}


FLinearColor CS::UI::Gold()
{
	return FLinearColor(0.92f, 0.76f, 0.42f, 1.f);
}


FLinearColor CS::UI::GoldFaint()
{
	const FLinearColor Base = Gold();
	return FLinearColor(Base.R, Base.G, Base.B, 0.35f);
}


FLinearColor CS::UI::BodyColor()
{
	return FLinearColor(0.93f, 0.89f, 0.80f, 0.95f);
}


FLinearColor CS::UI::DarkCard()
{
	return FLinearColor(0.020f, 0.023f, 0.035f, 0.96f);
}


FLinearColor CS::UI::DimColor()
{
	return FLinearColor(0.f, 0.f, 0.f, 0.72f);
}


FSlateFontInfo CS::UI::MakeFont(int32 Size, bool bTitle, bool bOutline)
{
	// 每次 LoadObject 命中对象缓存，开销可忽略；真正的强引用由 TextBlock 的 Font 属性持有。
	UFont* Font = LoadObject<UFont>(nullptr, bTitle ? TitleFontPath : BodyFontPath,
		nullptr, LOAD_NoWarn | LOAD_Quiet);

	FSlateFontInfo Info = Font
		? FSlateFontInfo(Font, static_cast<float>(Size))
		: FCoreStyle::GetDefaultFontStyle(bTitle ? TEXT("Bold") : TEXT("Regular"), Size);

	// 打包后排查用：每种字号只打一次，避免每帧刷屏。
	// 这条直接回答"文字看不见"是不是字体没进包 / 约定路径不存在导致的回退。
	{
		static TSet<int32> LoggedFontKeys;
		const int32 FontKey = (bTitle ? 1000 : 0) + Size;
		if (!LoggedFontKeys.Contains(FontKey))
		{
			LoggedFontKeys.Add(FontKey);
			UE_LOG(LogCSUI, Log, TEXT("[CS|UI] 字体 %s 字号 %d：%s（约定路径 %s）"),
				bTitle ? TEXT("标题") : TEXT("正文"),
				Size,
				Font ? TEXT("命中自定义字体") : TEXT("未找到，回退引擎默认字体"),
				bTitle ? TitleFontPath : BodyFontPath);
		}
	}

	if (bOutline)
	{
		// 金/白文字压在场景上容易糊，加一圈细黑描边
		Info.OutlineSettings = FFontOutlineSettings(1, FLinearColor(0.f, 0.f, 0.f, 0.85f));
	}

	return Info;
}


UOverlay* CS::UI::MakeModalRoot(UWidgetTree* Tree, FName Name, float DimOpacity)
{
	if (!Tree)
	{
		return nullptr;
	}

	UOverlay* Root = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), Name);
	if (!Root)
	{
		return nullptr;
	}

	UBorder* Dim = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(),
		FName(*(Name.ToString() + TEXT("_Dim"))));
	Dim->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, DimOpacity));

	// 关键：OverlaySlot 默认是左上对齐，不铺满。压暗层必须显式 Fill，
	// 否则它只有内容大小（这里是 0），屏幕上根本看不见——之前的"背景不黑"就是这个原因。
	if (UOverlaySlot* DimSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(Dim)))
	{
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);
	}

	return Root;
}


UBorder* CS::UI::MakeGoldFrame(UWidgetTree* Tree, FName Name, float Thickness)
{
	if (!Tree)
	{
		return nullptr;
	}

	UBorder* Frame = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
	Frame->SetBrushColor(Gold());
	Frame->SetPadding(FMargin(Thickness));
	return Frame;
}


UBorder* CS::UI::MakeCard(UWidgetTree* Tree, FName Name, FMargin Padding)
{
	if (!Tree)
	{
		return nullptr;
	}

	UBorder* Card = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
	Card->SetBrushColor(DarkCard());
	Card->SetPadding(Padding);
	return Card;
}


USizeBox* CS::UI::MakeDivider(UWidgetTree* Tree, FName Name)
{
	if (!Tree)
	{
		return nullptr;
	}

	USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), Name);
	Size->SetHeightOverride(1.f);

	UBorder* Line = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(),
		FName(*(Name.ToString() + TEXT("_Line"))));
	Line->SetBrushColor(GoldFaint());
	Size->SetContent(Line);

	return Size;
}


USizeBox* CS::UI::MakeDiamond(UWidgetTree* Tree, FName Name)
{
	if (!Tree)
	{
		return nullptr;
	}

	USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), Name);
	Size->SetWidthOverride(9.f);
	Size->SetHeightOverride(9.f);

	UBorder* Diamond = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(),
		FName(*(Name.ToString() + TEXT("_Shape"))));
	Diamond->SetBrushColor(Gold());
	// 正方形旋转 45° = 菱形，比贴图省一个资产
	Diamond->SetRenderTransform(FWidgetTransform(FVector2D::ZeroVector, FVector2D(1.f, 1.f),
		FVector2D::ZeroVector, 45.f));
	Size->SetContent(Diamond);

	return Size;
}


UTextBlock* CS::UI::MakeTitle(UWidgetTree* Tree, FName Name, const FText& Text, int32 Size)
{
	if (!Tree)
	{
		return nullptr;
	}

	UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Block->SetFont(MakeFont(Size, /*bTitle=*/true, /*bOutline=*/true));
	Block->SetColorAndOpacity(FSlateColor(Gold()));
	Block->SetJustification(ETextJustify::Center);
	Block->SetAutoWrapText(true);
	Block->SetText(Text);
	return Block;
}


UTextBlock* CS::UI::MakeBody(UWidgetTree* Tree, FName Name, const FText& Text, int32 Size)
{
	if (!Tree)
	{
		return nullptr;
	}

	UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Block->SetFont(MakeFont(Size, /*bTitle=*/false, /*bOutline=*/false));
	Block->SetColorAndOpacity(FSlateColor(BodyColor()));
	Block->SetAutoWrapText(true);
	Block->SetLineHeightPercentage(1.3f);
	Block->SetShadowOffset(FVector2D(1.f, 1.f));
	Block->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.75f));
	Block->SetText(Text);
	return Block;
}


UTextBlock* CS::UI::MakeHint(UWidgetTree* Tree, FName Name, const FText& Text)
{
	if (!Tree)
	{
		return nullptr;
	}

	UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Block->SetFont(MakeFont(15, /*bTitle=*/false, /*bOutline=*/false));
	Block->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.82f, 0.75f, 0.55f)));
	Block->SetJustification(ETextJustify::Center);
	Block->SetText(Text);
	return Block;
}


UButton* CS::UI::MakeButton(UWidgetTree* Tree, FName Name, const FText& Label, int32 FontSize)
{
	if (!Tree)
	{
		return nullptr;
	}

	UButton* Button = Tree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
	Button->SetBackgroundColor(FLinearColor(0.10f, 0.075f, 0.03f, 0.96f));

	UTextBlock* LabelText = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
		FName(*(Name.ToString() + TEXT("_Label"))));
	LabelText->SetText(Label);
	LabelText->SetFont(MakeFont(FontSize, /*bTitle=*/false, /*bOutline=*/true));
	LabelText->SetColorAndOpacity(FSlateColor(Gold()));
	LabelText->SetJustification(ETextJustify::Center);

	if (UButtonSlot* LabelSlot = Cast<UButtonSlot>(Button->SetContent(LabelText)))
	{
		LabelSlot->SetPadding(FMargin(18.f, 10.f));
		LabelSlot->SetHorizontalAlignment(HAlign_Center);
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}

	return Button;
}


void CS::UI::SkinText(UTextBlock* Text)
{
	if (!Text)
	{
		return;
	}

	const FSlateFontInfo Current = Text->GetFont();
	const int32 Size = FMath::RoundToInt(Current.Size);
	const int32 SafeSize = Size > 0 ? Size : 20;
	const bool bTitle = SafeSize >= 30;

	Text->SetFont(MakeFont(SafeSize, bTitle, bTitle));
	Text->SetColorAndOpacity(FSlateColor(bTitle ? Gold() : BodyColor()));

	if (!bTitle)
	{
		Text->SetShadowOffset(FVector2D(1.f, 1.f));
		Text->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f));
	}
}


void CS::UI::SkinButton(UButton* Button)
{
	if (!Button)
	{
		return;
	}

	Button->SetBackgroundColor(FLinearColor(0.10f, 0.075f, 0.03f, 0.96f));

	// 文字可能嵌在几层容器之下（Button → SizeBox → TextBlock），要递归找，
	// 只判断 GetContent() 会漏掉，表现就是"改了字号但屏幕上一模一样"。
	SkinLabelTexts(Button, 40);

	if (UButtonSlot* LabelSlot = Cast<UButtonSlot>(Button->Slot))
	{
		LabelSlot->SetPadding(FMargin(36.f, 18.f));
		LabelSlot->SetHorizontalAlignment(HAlign_Center);
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}

	// 1) 按钮内部若用 SizeBox 定死尺寸，把它抬到下限，按钮才会真的变大
	EnlargeSizeBoxes(Button, MenuButtonMinWidth, MenuButtonMinHeight);

	// 1b) 尺寸也可能定在按钮外面的 SizeBox 上（WBP 常见做法），
	//     往上找两层，固定尺寸抬到下限，没固定就补一个最小尺寸
	UWidget* Parent = Button->GetParent();
	for (int32 Depth = 0; Parent && Depth < 2; ++Depth, Parent = Parent->GetParent())
	{
		if (USizeBox* Size = Cast<USizeBox>(Parent))
		{
			if (Size->GetWidthOverride() > 0.f)
			{
				if (Size->GetWidthOverride() < MenuButtonMinWidth)
				{
					Size->SetWidthOverride(MenuButtonMinWidth);
				}
			}
			else
			{
				Size->SetMinDesiredWidth(MenuButtonMinWidth);
			}

			if (Size->GetHeightOverride() > 0.f)
			{
				if (Size->GetHeightOverride() < MenuButtonMinHeight)
				{
					Size->SetHeightOverride(MenuButtonMinHeight);
				}
			}
			else
			{
				Size->SetMinDesiredHeight(MenuButtonMinHeight);
			}
			break;
		}
	}

	// 2) 按钮直接放在 CanvasPanel 上时，槽位尺寸也要跟着放大：
	//    AutoSize=false 的固定槽会把控件裁回原大小
	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Button->Slot))
	{
		if (!CanvasSlot->GetAutoSize())
		{
			const FVector2D Current = CanvasSlot->GetSize();
			CanvasSlot->SetSize(FVector2D(
				FMath::Max(Current.X, static_cast<double>(MenuButtonMinWidth)),
				FMath::Max(Current.Y, static_cast<double>(MenuButtonMinHeight))));
		}
	}
	else if (UVerticalBoxSlot* VerticalSlot = Cast<UVerticalBoxSlot>(Button->Slot))
	{
		// 竖排菜单：放大后按钮之间容易贴住，统一留出间距
		VerticalSlot->SetPadding(FMargin(0.f, 12.f));
	}
}


void CS::UI::ApplySkinToTree(UWidgetTree* Tree)
{
	if (!Tree)
	{
		return;
	}

	// 不重建结构，只改样式：主菜单的按钮在蓝图里绑了事件，重建树会把 StartButton_1 弄丢
	int32 TextCount = 0;
	int32 ButtonCount = 0;
	Tree->ForEachWidget([&TextCount, &ButtonCount](UWidget* Widget)
	{
		if (UTextBlock* Text = Cast<UTextBlock>(Widget))
		{
			SkinText(Text);
			++TextCount;
		}
		else if (UButton* Button = Cast<UButton>(Widget))
		{
			SkinButton(Button);
			++ButtonCount;
		}
	});

	// 打一行日志方便确认皮肤真的跑到了：看不到这行说明走的不是 WBP_MainMenu
	UE_LOG(LogTemp, Log, TEXT("[CS|UI] 主菜单皮肤完成：文字 %d 个，按钮 %d 个（按钮下限 %.0fx%.0f）"),
		TextCount, ButtonCount, MenuButtonMinWidth, MenuButtonMinHeight);
}


void CS::UI::LogRebuildResult(const TCHAR* WidgetName, UWidgetTree* Tree, bool bCppLayout)
{
	const bool bHasRoot = Tree && Tree->RootWidget != nullptr;
	const TCHAR* const SafeName = WidgetName ? WidgetName : TEXT("?");

	UE_LOG(LogCSUI, Log, TEXT("[CS|UI] %s 重建：C++布局=%s 根节点=%s"),
		SafeName,
		bCppLayout ? TEXT("是") : TEXT("否"),
		bHasRoot ? TEXT("有") : TEXT("空"));

	if (!bHasRoot)
	{
		UE_LOG(LogCSUI, Error,
			TEXT("[CS|UI] %s 没有根节点，屏幕上会是空白。"
				 "查 BuildFantasyLayout 是否中途 return，以及 WidgetTree 是否被清空。"),
			SafeName);
	}
}
