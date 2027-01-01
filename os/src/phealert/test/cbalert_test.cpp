// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// cbalert_test.cpp -- host test of ../cbalert.h: pages of cell broadcast messages (3GPP TS 23.041), their text (TS 23.038), repetitions
#include "shim.h"
#include "../cbalert.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

typedef std::string Octets;
static Octets Head(int serial, int id, int dcs, int page, int pages)
	{
	const int h[6] = { serial >> 8, serial, id >> 8, id, dcs, page << 4 | pages };
	Octets o;
	for (int i = 0; i < 6; i++)
		o += (char)h[i];
	return o;
	}
// septets packed as TS 23.038 6.1.2.2 says, filled up with carriage returns to one page
static Octets Pack(Octets s, bool fill = true)
	{
	while (fill && s.size() < 93)
		s += '\r';
	Octets o((s.size() * 7 + 7) / 8, 0);
	for (size_t i = 0; i < s.size() * 7; i++)
		if (s[i / 7] >> (i % 7) & 1)
			o[i / 8] |= (char)(1 << (i % 8));
	return o;
	}
static Octets Wide(const std::u16string& s)
	{
	Octets o;
	for (char16_t c : s)
		{ o += (char)(c >> 8); o += (char)c; }
	return o;
	}

static TBuf<TCbMessages::KChars> gText;
static TInt gId, gSerial;
static TCbMessages gM;
static TInt Add(const Octets& o, TInt now) { return gM.Add(TDesC8(o.data(), (TInt)o.size()), now, gId, gSerial, gText); }
static std::u16string T() { return std::u16string(gText.Ptr(), gText.Length()); }

int main()
	{
	// one page, 7 bit
	CHECK(Pack("hello", false) == Octets("\xE8\x32\x9B\xFD\x06", 5));		// the well-known example
	CHECK(Pack("x").size() == 82);
	CHECK(Add(Head(0x4010, 4370, 0x0F, 1, 1) + Pack("Severe storm. Stay inside."), 0) == TCbMessages::EComplete);
	CHECK(gId == 4370 && gSerial == 0x4010 && T() == u"Severe storm. Stay inside.");
	// sent again: not shown again, for as long as it is being sent; a new update number is new, and so is another channel
	CHECK(Add(Head(0x4010, 4370, 0x0F, 1, 1) + Pack("Severe storm. Stay inside."), 60) == TCbMessages::ERepeated);
	CHECK(Add(Head(0x4010, 4370, 0x0F, 1, 1) + Pack("Severe storm. Stay inside."), 80000) == TCbMessages::ERepeated);
	CHECK(Add(Head(0x4010, 4370, 0x0F, 1, 1) + Pack("Severe storm. Stay inside."), 160000) == TCbMessages::ERepeated);
	CHECK(Add(Head(0x4011, 4370, 0x0F, 1, 1) + Pack("Over."), 160001) == TCbMessages::EComplete && T() == u"Over.");
	CHECK(Add(Head(0x4010, 4371, 0x0F, 1, 1) + Pack("B"), 160002) == TCbMessages::EComplete);
	CHECK(Add(Head(0x4010, 4370, 0x0F, 1, 1) + Pack("C"), 160000 + 86400) == TCbMessages::EComplete);

	// page parameter 0: a single page
	CHECK(Add(Head(0x4020, 4372, 0x0F, 0, 0) + Pack("D"), 300000) == TCbMessages::EComplete && T() == u"D");
	CHECK(Add(Head(0x4021, 4372, 0x0F, 0, 3) + Pack("E"), 300000) == TCbMessages::EComplete && T() == u"E");
	// three pages out of order, one of them twice, another message in between; a full page has no filling
	const Octets full(93, 'a');
	CHECK(Add(Head(0x4030, 4373, 0x0F, 3, 3) + Pack("end"), 300001) == TCbMessages::EWaits);
	CHECK(Add(Head(0x4030, 4373, 0x0F, 1, 3) + Pack(full), 300002) == TCbMessages::EWaits);
	CHECK(Add(Head(0x4030, 4373, 0x0F, 1, 3) + Pack(full), 300003) == TCbMessages::EWaits);
	CHECK(Add(Head(0x4031, 4374, 0x0F, 1, 1) + Pack("F"), 300004) == TCbMessages::EComplete && T() == u"F");
	CHECK(Add(Head(0x4030, 4373, 0x0F, 2, 3) + Pack("middle "), 300005) == TCbMessages::EComplete);
	CHECK(T() == std::u16string(93, u'a') + u"middle end");
	// the largest message there is
	for (int i = 1; i <= 15; i++)
		CHECK(Add(Head(0x4040, 4373, 0x0F, i, 15) + Pack(full), 300010) == (i < 15 ? TCbMessages::EWaits : TCbMessages::EComplete));
	CHECK(gText.Length() == 15 * 93);

	// alphabets: letters of the basic table, the extension table, a language in front, wide characters
	CHECK(Add(Head(0x4050, 4370, 0x01, 1, 1) + Pack(Octets("\x5B\x7E \x1B\x65 \x1B\x28\x1B\x29", 10)), 300020) == TCbMessages::EComplete);
	CHECK(T() == u"\u00C4\u00FC \u20AC {}");
	CHECK(Add(Head(0x4051, 4383, 0x10, 1, 1) + Pack("en\rFlood"), 300020) == TCbMessages::EComplete && T() == u"Flood");
	CHECK(Add(Head(0x4052, 4383, 0x11, 1, 1) + Pack("el", false) + Wide(u"\u03A3\u03B5\u03B9\u03C3\u03BC\u03CC\u03C2\r\r"), 300020) == TCbMessages::EComplete);
	CHECK(T() == u"\u03A3\u03B5\u03B9\u03C3\u03BC\u03CC\u03C2");
	CHECK(Add(Head(0x4053, 4370, 0x48, 1, 1) + Wide(u"\u5730\u9707"), 300020) == TCbMessages::EComplete && T() == u"\u5730\u9707");
	CHECK(Add(Head(0x4054, 4370, 0x44, 1, 1) + Octets("\x01\x02"), 300020) == TCbMessages::EComplete && T().empty());	// data

	// pages whose rest never came are forgotten; more open messages than there is room for
	CHECK(Add(Head(0x4060, 4375, 0x0F, 1, 2) + Pack("old"), 300100) == TCbMessages::EWaits);
	CHECK(Add(Head(0x4060, 4375, 0x0F, 2, 2) + Pack("late"), 300100 + 600) == TCbMessages::EWaits);
	for (int i = 0; i < 6; i++)
		CHECK(Add(Head(0x4070 + i, 4376, 0x0F, 1, 2) + Pack("1"), 301000 + i) == TCbMessages::EWaits);
	CHECK(Add(Head(0x4075, 4376, 0x0F, 2, 2) + Pack("2"), 301010) == TCbMessages::EComplete && T() == u"12");
	CHECK(Add(Head(0x4070, 4376, 0x0F, 2, 2) + Pack("2"), 301010) == TCbMessages::EWaits);		// its first page had to go

	// damaged
	CHECK(Add("", 302000) == TCbMessages::EDamaged && Add("\x40\x10\x11", 302000) == TCbMessages::EDamaged);
	CHECK(Add(Head(0x4080, 4370, 0x0F, 3, 2) + Pack("x"), 302000) == TCbMessages::EDamaged);
	CHECK(Add(Head(0x4080, 4370, 0x0F, 1, 1) + Pack("x") + "y", 302000) == TCbMessages::EDamaged);
	CHECK(Add(Head(0x4081, 4370, 0x0F, 1, 2) + Pack("x"), 302000) == TCbMessages::EWaits);
	CHECK(Add(Head(0x4081, 4370, 0x0F, 2, 3) + Pack("x"), 302000) == TCbMessages::EDamaged);
	CHECK(Add(Head(0x4082, 4370, 0x0F, 1, 1), 302000) == TCbMessages::EComplete && T().empty());
	for (int n = 0; n < 300000; n++)
		{
		Octets o;
		for (int k = rand() % 90; k > 0; k--)
			o += (char)(rand() % 5 ? rand() : 0x11);
		Add(o, 400000 + n / 10);
		}

	// languages: in front of the text, by table, not said
	{
	struct { int dcs; const char* front; int want; } const l[] = {
		{ 0x10, "en\r", 'e' << 8 | 'n' }, { 0x10, "zu\r", 'z' << 8 | 'u' }, { 0x11, "el", 'e' << 8 | 'l' }, { 0x01, "x", 'e' << 8 | 'n' }, { 0x00, "x", 'd' << 8 | 'e' },
		{ 0x0B, "x", 'e' << 8 | 'l' }, { 0x0E, "x", 'p' << 8 | 'l' }, { 0x0F, "x", 0 }, { 0x20, "x", 'c' << 8 | 's' }, { 0x24, "x", 'i' << 8 | 's' }, { 0x25, "x", 0 }, { 0x48, "x", 0 } };
	for (auto& t : l)
		{
		const Octets o = Head(1, 4383, t.dcs, 1, 1) + Pack(t.front);
		CHECK(TCbText::Language(TDesC8(o.data(), (TInt)o.size())) == t.want);
		}
	}
	// channels
	CHECK(TCbChannel::Kind(4370) == TCbChannel::ENational && TCbChannel::Kind(4383) == TCbChannel::ENational && TCbChannel::Always(4383));
	CHECK(TCbChannel::Kind(4371) == TCbChannel::EExtreme && TCbChannel::Kind(4385) == TCbChannel::EExtreme && !TCbChannel::Always(4371));
	CHECK(TCbChannel::Kind(4373) == TCbChannel::ESevere && TCbChannel::Kind(4378) == TCbChannel::ESevere && TCbChannel::Kind(4391) == TCbChannel::ESevere);
	CHECK(TCbChannel::Kind(4379) == TCbChannel::EMissingChild && TCbChannel::Kind(4392) == TCbChannel::EMissingChild);
	CHECK(TCbChannel::Kind(4380) == TCbChannel::ETest && TCbChannel::Kind(4395) == TCbChannel::ETest && TCbChannel::Kind(4398) == TCbChannel::ETest);
	CHECK(TCbChannel::Kind(4396) == TCbChannel::EPublicSafety && TCbChannel::Kind(4355) == TCbChannel::ETest && TCbChannel::Always(4352));
	CHECK(TCbChannel::Kind(50) == TCbChannel::ENone && TCbChannel::Kind(4369) == TCbChannel::ENone && TCbChannel::Kind(4400) == TCbChannel::ENone);
	CHECK(!TCbChannel::Always(4355) && !TCbChannel::Always(50) && TCbChannel::Further(4383) && !TCbChannel::Further(4382) && TCbChannel::Further(4399));
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}
