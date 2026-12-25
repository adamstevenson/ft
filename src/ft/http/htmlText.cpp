#include "htmlText.h"

#include "encoding.h"
#include "regex.h"
#include "text.h"

#include <array>
#include <cstdint>
#include <set>
#include <unordered_map>

namespace {
	constexpr std::uint32_t HIGHEST_CODE_POINT = 0x10FFFF;
	// 1114111, the highest code point.
	constexpr std::size_t MOST_CODE_DIGITS = 7;
	const std::string ENTITY = "~&(?:#[xX]([0-9a-fA-F]+)|#([0-9]+)|([a-zA-Z0-9]+));~";
	// The names of 160 and the characters after it, one each.
	constexpr const char* LATIN_NAMES = "nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg "
		"macr deg plusmn sup2 sup3 acute micro para middot cedil sup1 ordm raquo frac14 frac12 frac34 iquest Agrave "
		"Aacute Acirc Atilde Auml Aring AElig Ccedil Egrave Eacute Ecirc Euml Igrave Iacute Icirc Iuml ETH Ntilde "
		"Ograve Oacute Ocirc Otilde Ouml times Oslash Ugrave Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc "
		"atilde auml aring aelig ccedil egrave eacute ecirc euml igrave iacute icirc iuml eth ntilde ograve oacute "
		"ocirc otilde ouml divide oslash ugrave uacute ucirc uuml yacute thorn yuml";
	constexpr const char* NAMED_CODES =
		"quot 34 amp 38 apos 39 lt 60 gt 62 QUOT 34 AMP 38 LT 60 GT 62 COPY 169 REG 174 TRADE 8482 Tab 9 "
		"NewLine 10 excl 33 num 35 dollar 36 percnt 37 lpar 40 rpar 41 ast 42 plus 43 comma 44 "
		"period 46 sol 47 colon 58 semi 59 equals 61 quest 63 commat 64 lbrack 91 lsqb 91 bsol 92 rbrack 93 rsqb 93 "
		"Hat 94 lowbar 95 grave 96 lbrace 123 lcub 123 vert 124 verbar 124 rbrace 125 rcub 125 Abreve 258 abreve 259 "
		"Aogon 260 aogon 261 Cacute 262 cacute 263 Ccaron 268 ccaron 269 Dcaron 270 dcaron 271 Dstrok 272 dstrok 273 "
		"Eogon 280 eogon 281 Ecaron 282 ecaron 283 Gbreve 286 gbreve 287 Idot 304 inodot 305 Lstrok 321 lstrok 322 "
		"Nacute 323 nacute 324 Ncaron 327 ncaron 328 Odblac 336 odblac 337 OElig 338 oelig 339 Rcaron 344 rcaron 345 "
		"Sacute 346 sacute 347 Scedil 350 scedil 351 Scaron 352 scaron 353 Tcaron 356 tcaron 357 Uring 366 uring 367 "
		"Udblac 368 udblac 369 Yuml 376 Zacute 377 zacute 378 Zdot 379 zdot 380 Zcaron 381 zcaron 382 fnof 402 "
		"circ 710 tilde 732 Alpha 913 Beta 914 Gamma 915 Delta 916 Epsilon 917 Zeta 918 Eta 919 Theta 920 Iota 921 "
		"Kappa 922 Lambda 923 Mu 924 Nu 925 Xi 926 Omicron 927 Pi 928 Rho 929 Sigma 931 Tau 932 Upsilon 933 Phi 934 "
		"Chi 935 Psi 936 Omega 937 alpha 945 beta 946 gamma 947 delta 948 epsilon 949 zeta 950 eta 951 theta 952 "
		"iota 953 kappa 954 lambda 955 mu 956 nu 957 xi 958 omicron 959 pi 960 rho 961 sigmaf 962 sigma 963 tau 964 "
		"upsilon 965 phi 966 chi 967 psi 968 omega 969 thetasym 977 upsih 978 piv 982 ensp 8194 emsp 8195 emsp13 8196 "
		"emsp14 8197 numsp 8199 puncsp 8200 thinsp 8201 hairsp 8202 zwnj 8204 zwj 8205 lrm 8206 rlm 8207 hyphen 8208 "
		"dash 8208 ndash 8211 mdash 8212 horbar 8213 lsquo 8216 rsquo 8217 sbquo 8218 ldquo 8220 rdquo 8221 bdquo 8222 "
		"dagger 8224 Dagger 8225 bull 8226 nldr 8229 hellip 8230 mldr 8230 permil 8240 prime 8242 Prime 8243 "
		"lsaquo 8249 rsaquo 8250 oline 8254 frasl 8260 euro 8364 image 8465 numero 8470 copysr 8471 weierp 8472 "
		"real 8476 trade 8482 alefsym 8501 larr 8592 uarr 8593 rarr 8594 darr 8595 harr 8596 crarr 8629 lArr 8656 "
		"uArr 8657 rArr 8658 dArr 8659 hArr 8660 forall 8704 part 8706 exist 8707 empty 8709 nabla 8711 isin 8712 "
		"notin 8713 ni 8715 prod 8719 sum 8721 minus 8722 lowast 8727 radic 8730 prop 8733 infin 8734 ang 8736 "
		"and 8743 or 8744 cap 8745 cup 8746 int 8747 there4 8756 sim 8764 cong 8773 asymp 8776 ne 8800 equiv 8801 "
		"le 8804 ge 8805 sub 8834 sup 8835 nsub 8836 sube 8838 supe 8839 oplus 8853 otimes 8855 perp 8869 sdot 8901 "
		"lceil 8968 rceil 8969 lfloor 8970 rfloor 8971 squ 9633 loz 9674 starf 9733 star 9734 phone 9742 spades 9824 "
		"clubs 9827 hearts 9829 diams 9830 check 10003 cross 10007 lang 10216 rang 10217";

	using namedCharacters = std::unordered_map<std::string, std::uint32_t>;

	const namedCharacters& characterNames() {
		static const namedCharacters characters = [] {
			namedCharacters named;
			std::uint32_t code = 160;
			for(const std::string& name : text::split(" ", LATIN_NAMES)) named[name] = code++;
			const Strings words = text::split(" ", NAMED_CODES);
			const std::size_t count = words.size();
			for(std::size_t index = 0; index + 1 < count; index += 2) {
				named[words[index]] = static_cast<std::uint32_t>(text::toInteger(words[index + 1]));
			}
			return named;
		}();
		return characters;
	}

	// The characters HTML 5 lets a number stand for: no controls, surrogates or noncharacters.
	bool isAllowed(std::uint32_t code) {
		if(code == '\t' || code == '\n' || code == '\f' || (code >= 0x20 && code <= 0x7E)) return true;
		const bool isSurrogate = code >= 0xD800 && code <= 0xDFFF;
		const bool isNoncharacter = (code & 0xFFFE) == 0xFFFE || (code >= 0xFDD0 && code <= 0xFDEF);
		return code >= 0xA0 && code <= HIGHEST_CODE_POINT && !isSurrogate && !isNoncharacter;
	}

	// A number from 128 to 159 is that byte of windows-1252, as HTML 5 has it; 0 for the bytes without a character.
	constexpr std::uint32_t FIRST_WINDOWS_CODE = 128;
	constexpr std::array<std::uint32_t, 32> WINDOWS_CODES = {0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
		0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
		0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178};

	std::uint32_t meantBy(std::uint32_t code) {
		const bool isWindowsCode = code >= FIRST_WINDOWS_CODE && code < FIRST_WINDOWS_CODE + WINDOWS_CODES.size();
		if(!isWindowsCode) return code;
		return WINDOWS_CODES[code - FIRST_WINDOWS_CODE];
	}

	std::string numbered(const std::string& digits, int radix, const std::string& written) {
		const std::string significant = text::trimLeft(digits, "0");
		if(significant.empty() || significant.size() > MOST_CODE_DIGITS) return written;
		const auto code = meantBy(static_cast<std::uint32_t>(std::stoul(significant, nullptr, radix)));
		if(!isAllowed(code)) return written;
		return encoding::characterFor(code);
	}

	std::string characterOf(const regex::match& entity) {
		if(entity.has(1)) return numbered(entity[1], 16, entity[0]);
		if(entity.has(2)) return numbered(entity[2], 10, entity[0]);
		const auto named = characterNames().find(entity[3]);
		if(named == characterNames().end()) return entity[0];
		return encoding::characterFor(named->second);
	}

	constexpr std::string_view COMMENT = "<!--";
	// Code, styling, and the head, whose title is shown apart.
	constexpr std::string_view HIDDEN_ELEMENTS[] = {"head", "script", "style", "noscript", "template", "svg"};
	constexpr std::string_view NAME_ENDS = " \t\n\f\r/>";

	// Finds where the hidden parts of a page end. A plain search, as PCRE gives up on a script of a megabyte.
	class hiddenParts {
	public:
		explicit hiddenParts(std::string_view html) : html(text::lower(html)) {}

		// The offset after the hidden part that starts with this <; npos when none does, or when it is never closed.
		std::size_t endOf(std::size_t start) {
			const std::string_view tag = std::string_view(html).substr(start);
			if(text::startsWith(tag, COMMENT)) return endOfComment(start);
			for(const std::string_view name : HIDDEN_ELEMENTS) {
				const bool opensIt = text::startsWith(tag.substr(1), name) && endsName(start + 1 + name.size());
				if(opensIt) return endOfElement(name, start);
			}
			return text::npos;
		}

	private:
		// In lower case, each byte at its place in the page.
		std::string html;
		// What is never closed after some place is not looked for again after a later one.
		std::set<std::string_view> neverClosed;

		bool endsName(std::size_t at) const {
			return at < html.size() && text::contains(NAME_ENDS, std::string_view(html).substr(at, 1));
		}

		// <!--> is a comment too.
		std::size_t endOfComment(std::size_t start) {
			if(neverClosed.contains(COMMENT)) return text::npos;
			const std::size_t close = html.find("-->", start + 2);
			if(close != text::npos) return close + 3;
			neverClosed.insert(COMMENT);
			return text::npos;
		}

		std::size_t endOfElement(std::string_view name, std::size_t start) {
			if(neverClosed.contains(name)) return text::npos;
			const std::string closing = "</" + std::string(name);
			std::size_t close = html.find(closing, start);
			while(close != text::npos && !endsName(close + closing.size())) close = html.find(closing, close + 1);
			if(close != text::npos) close = html.find('>', close);
			if(close != text::npos) return close + 1;
			neverClosed.insert(name);
			return text::npos;
		}
	};
}

std::string htmlText::decoded(std::string_view html) {
	return regex::replaceEach(ENTITY, characterOf, html);
}

std::string htmlText::visibleMarkup(std::string_view html) {
	hiddenParts hidden(html);
	std::string visible;
	std::size_t copied = 0;
	std::size_t tag = html.find('<');
	while(tag != text::npos) {
		const std::size_t end = hidden.endOf(tag);
		if(end == text::npos) {
			tag = html.find('<', tag + 1);
			continue;
		}
		visible.append(html, copied, tag - copied).append(" ");
		copied = end;
		tag = html.find('<', end);
	}
	return visible.append(html, copied);
}
