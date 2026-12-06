#include "Core/RVGlyphs.h"

#include "GameFramework/HUD.h"

namespace
{
	struct FGlyphDef
	{
		TCHAR Char;
		uint8 Rows[RVGlyphs::GlyphH];
	};

	// 位序：bit4 = 最左列，bit0 = 最右列。
	// 只放 HUD 真正用得到的字符：数字、符号、小写 x（"x2" 这种倍率写法）。
	const FGlyphDef GlyphTable[] =
	{
		{ '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } },
		{ '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
		{ '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } },
		{ '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
		{ '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } },
		{ '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
		{ '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } },
		{ '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
		{ '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } },
		{ '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
		{ '+', { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 } },
		{ '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
		{ '/', { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 } },
		{ '!', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 } },
		{ '%', { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 } },
		{ 'x', { 0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11 } },
		{ '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06 } },
		{ ':', { 0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00 } },
		{ '?', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 } },
		{ ' ', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
	};
}

const uint8* RVGlyphs::Get(TCHAR C)
{
	for (const FGlyphDef& Def : GlyphTable)
	{
		if (Def.Char == C)
		{
			return Def.Rows;
		}
	}
	return nullptr;
}

int32 RVGlyphs::Measure(const FString& Text)
{
	if (Text.IsEmpty())
	{
		return 0;
	}
	return Text.Len() * GlyphW + (Text.Len() - 1) * Spacing;
}

int32 RVGlyphs::GetGlyphCount()
{
	return UE_ARRAY_COUNT(GlyphTable);
}

void RVGlyphs::Draw(AHUD* HUD, const FString& Text, float X, float Y, float Unit, float GlyphScale,
	const FLinearColor& Color)
{
	if (!HUD || Unit <= 0.0f || GlyphScale <= 0.0f || Text.IsEmpty())
	{
		return;
	}

	// 位置按布局单位换算，字形大小按 GlyphScale 单独放大 —— 两者必须分开。
	const float G = Unit * GlyphScale;
	const float BaseX = X * Unit;
	const float BaseY = Y * Unit;
	float CX = BaseX;

	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		const uint8* Rows = RVGlyphs::Get(Text[Index]);
		if (!Rows)
		{
			CX += static_cast<float>(GlyphW + Spacing) * G;
			continue;
		}

		for (int32 Row = 0; Row < GlyphH; ++Row)
		{
			const uint8 Bits = Rows[Row];
			if (Bits == 0)
			{
				continue;
			}

			int32 Col = 0;
			while (Col < GlyphW)
			{
				// 跳过空列，把接下来连续的亮列合并成一个矩形
				if (((Bits >> (GlyphW - 1 - Col)) & 1) == 0)
				{
					++Col;
					continue;
				}

				int32 Run = 1;
				while (Col + Run < GlyphW && ((Bits >> (GlyphW - 1 - Col - Run)) & 1) == 1)
				{
					++Run;
				}

				HUD->DrawRect(Color,
					CX + static_cast<float>(Col) * G,
					BaseY + static_cast<float>(Row) * G,
					static_cast<float>(Run) * G,
					G);
				Col += Run;
			}
		}

		CX += static_cast<float>(GlyphW + Spacing) * G;
	}
}
