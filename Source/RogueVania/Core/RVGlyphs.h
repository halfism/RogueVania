#pragma once

#include "CoreMinimal.h"

class AHUD;

/**
 * 5x7 点阵字形表：像素 HUD 的全部文字都走它。
 *
 * 为什么不用引擎字体：引擎字体是矢量/有向距离场，在 480x270 的内部画面上会糊成灰边；
 * 为什么不用贴图字体：本工程立了「零贴图」的铁律（正交正交捕获下贴图采样不可控）。
 * 所以字形就是一张写在代码里的位图表，画的时候逐点 DrawRect —— 天然硬边、天然像素对齐。
 *
 * 坐标约定：所有量都是**内部像素**（480x270 那套），不是屏幕像素。
 * 画的时候乘上整数倍率（1920/480 = 4），像素网格才不会被切碎。
 */
namespace RVGlyphs
{
	/** 字形宽（列）。 */
	static constexpr int32 GlyphW = 5;
	/** 字形高（行）。 */
	static constexpr int32 GlyphH = 7;
	/** 字距（内部像素）。 */
	static constexpr int32 Spacing = 1;

	/**
	 * 取字形：返回 7 行、每行低 5 位有效（bit4 = 最左列，bit0 = 最右列）。
	 * 没有该字符返回 nullptr（调用方按空白处理，不要画方块占位）。
	 */
	const uint8* Get(TCHAR C);

	/** 文本宽度（内部像素，pixel=1 时）。空串返回 0。 */
	int32 Measure(const FString& Text);

	/**
	 * 画文本。
	 *   X/Y   —— 内部像素坐标（480x270 那套布局）
	 *   Unit  —— 1 个内部像素等于多少屏幕像素（整数倍率，如 4）
	 *   GlyphScale —— 字形本身放大几倍（1 = 7 内部像素高，2 = 14）
	 *
	 * 为什么把 Unit 和 GlyphScale 分开：位置永远按布局单位换算，字形大小可以单独放大，
	 * 两者混成一个参数时，"放大 2 倍的字"会把它的位置也推出屏幕（B6 踩过）。
	 */
	void Draw(AHUD* HUD, const FString& Text, float X, float Y, float Unit, float GlyphScale,
		const FLinearColor& Color);

	/** 表里有多少个字形（日志/探针用）。 */
	int32 GetGlyphCount();
}
