// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// phekeyboard.h -- OURS: an on-screen keyboard for programs that need keys and not text: the screen of a virtual machine, a terminal. It
// has Esc, Tab, Ctrl, Alt and the arrows, and tells which key goes down and up by evdev's numbers (US layout); the receiver makes
// characters of them, and repeats a held key itself. Ctrl, Alt and Shift stay down for the next key (a tap) until it is up.
#ifndef __PHEKEYBOARD_H__
#define __PHEKEYBOARD_H__
#include <coecntrl.h>
#include <eikenv.h>

class MPheKeys { public: virtual void Key(TInt aCode, TBool aDown) = 0; };

class CPheKeyboard : public CCoeControl
	{
public:
	enum { EEsc = 1, EBack = 14, ETab = 15, EEnter = 28, ECtrl = 29, EShift = 42, EAlt = 56, ESpace = 57, EDelete = 111, EPage = -1 };
	void ConstructL(const CCoeControl& aParent, MPheKeys* aKeys)
		{
		iKeys = aKeys;
		iDown = -1;
		SetContainerWindowL(aParent);
		}
	// the height that suits a width: five rows
	static TInt HeightFor(const TSize& aScreen) { return Min(aScreen.iHeight * 2 / 5, 230); }
	void HandlePointerEventL(const TPointerEvent& aEvent)
		{
		if (aEvent.iType == TPointerEvent::EButton1Down) Press(At(aEvent.iPosition));
		else if (aEvent.iType == TPointerEvent::EButton1Up) Release();
		}
	void Release()
		{
		if (iDown < 0) return;
		const TInt code = KeyAt(iDown).iCode;
		iDown = -1;
		if (code > 0)
			{
			iKeys->Key(code, EFalse);
			const TInt held[] = { ECtrl, EAlt, EShift };
			for (TInt i = 0; i < 3; ++i) if (iHeld & (1 << i)) iKeys->Key(held[i], EFalse);
			iHeld = 0;
			}
		DrawDeferred();
		}
private:
	struct TKeyCap { const TText* iPlain; const TText* iShifted; TInt iCode; TInt iWidth; };		// iWidth: tenths of a row
	enum { KRows = 5, KKeys = 46 };
	static const TKeyCap* Caps(TInt aPage, TInt& aCount)
		{
		static const TKeyCap KLetters[] = {
			{ _S("Esc"), 0, EEsc, 13 }, { _S("Tab"), 0, ETab, 13 }, { _S("Ctrl"), 0, ECtrl, 14 }, { _S("Alt"), 0, EAlt, 13 },
			{ _S("\x2190"), 0, 105, 12 }, { _S("\x2191"), 0, 103, 12 }, { _S("\x2193"), 0, 108, 11 }, { _S("\x2192"), 0, 106, 12 },
			{ _S("q"), _S("Q"), 16, 10 }, { _S("w"), _S("W"), 17, 10 }, { _S("e"), _S("E"), 18, 10 }, { _S("r"), _S("R"), 19, 10 }, { _S("t"), _S("T"), 20, 10 },
			{ _S("y"), _S("Y"), 21, 10 }, { _S("u"), _S("U"), 22, 10 }, { _S("i"), _S("I"), 23, 10 }, { _S("o"), _S("O"), 24, 10 }, { _S("p"), _S("P"), 25, 10 },
			{ _S("a"), _S("A"), 30, 11 }, { _S("s"), _S("S"), 31, 11 }, { _S("d"), _S("D"), 32, 11 }, { _S("f"), _S("F"), 33, 11 }, { _S("g"), _S("G"), 34, 12 },
			{ _S("h"), _S("H"), 35, 11 }, { _S("j"), _S("J"), 36, 11 }, { _S("k"), _S("K"), 37, 11 }, { _S("l"), _S("L"), 38, 11 },
			{ _S("\x21E7"), 0, EShift, 15 }, { _S("z"), _S("Z"), 44, 10 }, { _S("x"), _S("X"), 45, 10 }, { _S("c"), _S("C"), 46, 10 }, { _S("v"), _S("V"), 47, 10 },
			{ _S("b"), _S("B"), 48, 10 }, { _S("n"), _S("N"), 49, 10 }, { _S("m"), _S("M"), 50, 10 }, { _S("\x232B"), 0, EBack, 15 },
			{ _S("?123"), 0, EPage, 15 }, { _S("/"), _S("?"), 53, 10 }, { _S("-"), _S("_"), 12, 10 }, { _S(" "), 0, ESpace, 35 }, { _S("."), _S(">"), 52, 10 },
			{ _S("\x23CE"), 0, EEnter, 20 } };
		static const TKeyCap KSigns[] = {
			{ _S("Esc"), 0, EEsc, 13 }, { _S("Tab"), 0, ETab, 13 }, { _S("Ctrl"), 0, ECtrl, 14 }, { _S("Alt"), 0, EAlt, 13 },
			{ _S("Home"), 0, 102, 12 }, { _S("PgUp"), 0, 104, 12 }, { _S("PgDn"), 0, 109, 11 }, { _S("End"), 0, 107, 12 },
			{ _S("1"), _S("!"), 2, 10 }, { _S("2"), _S("@"), 3, 10 }, { _S("3"), _S("#"), 4, 10 }, { _S("4"), _S("$"), 5, 10 }, { _S("5"), _S("%"), 6, 10 },
			{ _S("6"), _S("^"), 7, 10 }, { _S("7"), _S("&"), 8, 10 }, { _S("8"), _S("*"), 9, 10 }, { _S("9"), _S("("), 10, 10 }, { _S("0"), _S(")"), 11, 10 },
			{ _S("-"), _S("_"), 12, 11 }, { _S("="), _S("+"), 13, 11 }, { _S("["), _S("{"), 26, 11 }, { _S("]"), _S("}"), 27, 11 }, { _S("\\"), _S("|"), 43, 12 },
			{ _S(";"), _S(":"), 39, 11 }, { _S("'"), _S("\""), 40, 11 }, { _S("`"), _S("~"), 41, 11 }, { _S("Del"), 0, EDelete, 11 },
			{ _S("\x21E7"), 0, EShift, 15 }, { _S("F1"), 0, 59, 10 }, { _S("F2"), 0, 60, 10 }, { _S("F3"), 0, 61, 10 }, { _S("F4"), 0, 62, 10 },
			{ _S("F5"), 0, 63, 10 }, { _S("F10"), 0, 68, 10 }, { _S("F12"), 0, 88, 10 }, { _S("\x232B"), 0, EBack, 15 },
			{ _S("abc"), 0, EPage, 15 }, { _S("/"), _S("?"), 53, 10 }, { _S(","), _S("<"), 51, 10 }, { _S(" "), 0, ESpace, 35 }, { _S("."), _S(">"), 52, 10 },
			{ _S("\x23CE"), 0, EEnter, 20 } };
		aCount = aPage ? sizeof(KSigns) / sizeof(KSigns[0]) : sizeof(KLetters) / sizeof(KLetters[0]);
		return aPage ? KSigns : KLetters;
		}
	const TKeyCap& KeyAt(TInt aIndex) const { TInt n; return Caps(iPage, n)[aIndex]; }
	TRect Place(TInt aIndex) const				// the keys fill the rows one after the other, 100 tenths each
		{
		TInt n, row = 0, x = 0;
		const TKeyCap* const k = Caps(iPage, n);
		for (TInt i = 0; i < aIndex; ++i) { x += k[i].iWidth; if (x >= 100) { x = 0; ++row; } }
		const TRect r = Rect();
		return TRect(r.iTl.iX + x * r.Width() / 100, r.iTl.iY + row * r.Height() / KRows,
			r.iTl.iX + (x + k[aIndex].iWidth) * r.Width() / 100, r.iTl.iY + (row + 1) * r.Height() / KRows);
		}
	TInt At(const TPoint& aAt) const
		{
		TInt n;
		Caps(iPage, n);
		for (TInt i = 0; i < n; ++i) if (Place(i).Contains(aAt)) return i;
		return -1;
		}
	void Press(TInt aIndex)
		{
		if (aIndex < 0 || iDown >= 0) return;
		const TInt code = KeyAt(aIndex).iCode;
		if (code == EPage) { iPage = !iPage; DrawDeferred(); return; }
		const TInt bit = code == ECtrl ? 1 : code == EAlt ? 2 : code == EShift ? 4 : 0;
		if (bit) { iHeld ^= bit; iKeys->Key(code, (iHeld & bit) != 0); }
		else { iDown = aIndex; iKeys->Key(code, ETrue); }
		DrawDeferred();
		}
	// the signs that not every font has are drawn: arrows, shift, backspace, enter
	static TBool Sign(CWindowGc& aGc, const TRect& aKey, TText aSign)
		{
		static const TInt8 KLeft[] = { 6,0, -6,0, -1,-5, -6,0, -1,5 };
		static const TInt8 KUp[] = { 0,6, 0,-6, -5,-1, 0,-6, 5,-1 };
		static const TInt8 KRight[] = { -6,0, 6,0, 1,-5, 6,0, 1,5 };
		static const TInt8 KDown[] = { 0,-6, 0,6, -5,1, 0,6, 5,1 };
		static const TInt8 KShift[] = { 0,-7, 7,0, 3,0, 3,6, -3,6, -3,0, -7,0, 0,-7 };
		static const TInt8 KBack[] = { -9,0, -3,-6, 9,-6, 9,6, -3,6, -9,0 };
		static const TInt8 KEnter[] = { 7,-6, 7,2, -6,2, -2,-2, -6,2, -2,6 };
		const TInt8* at;
		TInt n;
		switch (aSign)
			{
			case 0x2190: at = KLeft; n = 5; break;
			case 0x2191: at = KUp; n = 5; break;
			case 0x2192: at = KRight; n = 5; break;
			case 0x2193: at = KDown; n = 5; break;
			case 0x21E7: at = KShift; n = 8; break;
			case 0x232B: at = KBack; n = 6; break;
			case 0x23CE: at = KEnter; n = 6; break;
			default: return EFalse;
			}
		const TPoint c = aKey.Center();
		aGc.SetPenStyle(CGraphicsContext::ESolidPen);
		aGc.SetPenColor(TRgb(0xEE, 0xF4, 0xF4));
		aGc.SetPenSize(TSize(2, 2));
		for (TInt i = 1; i < n; ++i) aGc.DrawLine(c + TPoint(at[2 * i - 2], at[2 * i - 1]), c + TPoint(at[2 * i], at[2 * i + 1]));
		if (aSign == 0x232B)
			{
			aGc.DrawLine(c + TPoint(0, -3), c + TPoint(6, 3));
			aGc.DrawLine(c + TPoint(0, 3), c + TPoint(6, -3));
			}
		aGc.SetPenSize(TSize(1, 1));
		return ETrue;
		}
	void Draw(const TRect&) const
		{
		CWindowGc& gc = SystemGc();
		gc.SetPenStyle(CGraphicsContext::ENullPen);
		gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
		gc.SetBrushColor(TRgb(0x14, 0x1A, 0x1C));
		gc.DrawRect(Rect());
		const CFont* const letters = iEikonEnv->NormalFont();
		const CFont* const words = iEikonEnv->DenseFont();
		TInt n;
		const TKeyCap* const k = Caps(iPage, n);
		for (TInt i = 0; i < n; ++i)
			{
			TRect r = Place(i);
			r.Shrink(2, 2);
			const TInt c = k[i].iCode, bit = c == ECtrl ? 1 : c == EAlt ? 2 : c == EShift ? 4 : 0;
			const TBool lit = i == iDown || (iHeld & bit);
			gc.SetPenStyle(CGraphicsContext::ENullPen);
			gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
			gc.SetBrushColor(lit ? TRgb(0x1F, 0x8A, 0x80) : k[i].iShifted || c == ESpace ? TRgb(0x37, 0x42, 0x46) : TRgb(0x25, 0x2E, 0x31));
			gc.DrawRoundRect(r, TSize(5, 5));
			if (Sign(gc, r, k[i].iPlain[0])) continue;
			const TPtrC text((iHeld & 4) && k[i].iShifted ? k[i].iShifted : k[i].iPlain);
			const CFont* const f = text.Length() > 1 ? words : letters;
			gc.UseFont(f);
			gc.SetBrushStyle(CGraphicsContext::ENullBrush);
			gc.SetPenStyle(CGraphicsContext::ESolidPen);
			gc.SetPenColor(TRgb(0xEE, 0xF4, 0xF4));
			gc.DrawText(text, r, (r.Height() + f->AscentInPixels()) / 2 - 1, CGraphicsContext::ECenter);
			gc.DiscardFont();
			}
		}

	MPheKeys* iKeys;
	TInt iPage, iHeld, iDown;
	};
#endif
