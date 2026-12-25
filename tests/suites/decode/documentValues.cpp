// No value of a serialized document is lost or shown as something else.
#include "encodedText.h"
#include "testCase.h"

namespace {
	void holds(testCase& test, const std::string& format, const std::string& hex, const std::string& json) {
		test.same(format + " " + json, encodedText::decode(encodedText::decode(hex, "hex"), format), json);
	}

	void keysThatLookAlike(testCase& test) {
		holds(test, "cbor", "a261316161016162", R"~({"1":"a","1 (2)":"b"})~");
		holds(test, "msgpack", "82a131a16101a162", R"~({"1":"a","1 (2)":"b"})~");
		holds(test, "cbor", "a3613161616531202832296162016163", R"~({"1":"a","1 (2)":"b","1 (3)":"c"})~");
		std::string repeated = std::string("\xdf\x00\x03\x0d\x40", 5) + text::repeat("\x01\x02", 200000);
		test.write("repeated", repeated);
		const programAnswer many = test.ft({"decode", "--as", "msgpack", "--file", "repeated"});
		test.answers("one key 200,000 times", many, 0, "\"1 (3)\": 2");
		test.inTime("takes no time that grows with the square", many, 10);
	}

	void propertiesOfOneName(testCase& test) {
		const auto isRead = [&test](const std::string& written, const std::string& json) {
			test.same("php " + json, encodedText::decode(written, "php"), json);
		};
		const std::string ofParent = std::string("s:4:\"\0A\0x\";i:1;", 15);
		isRead("O:1:\"B\":2:{" + ofParent + std::string("s:4:\"\0B\0x\";i:2;", 15) + "}",
			R"~({"__class":"B","x":1,"x (B)":2})~");
		isRead("O:1:\"B\":2:{" + ofParent + "s:1:\"x\";i:3;}", R"~({"__class":"B","x":1,"x (2)":3})~");
		isRead("O:1:\"B\":1:{s:7:\"__class\";i:7;}", R"~({"__class":"B","__class (2)":7})~");
	}

	void bytesAndTexts(testCase& test) {
		holds(test, "cbor", "4401020304", "\"0x01020304\"");
		holds(test, "cbor", "5f42010242 0304ff", "\"0x01020304\"");
		holds(test, "cbor", "43616263", "\"abc\"");
		holds(test, "cbor", "6101", "\"\\u0001\"");
		holds(test, "msgpack", "c403010203", "\"0x010203\"");
		holds(test, "msgpack", "c403616263", "\"abc\"");
		holds(test, "msgpack", "a101", "\"\\u0001\"");
	}

	void numbersInBytes(testCase& test) {
		holds(test, "cbor", "c249010000000000000000", R"~({"tag":2,"value":"0x010000000000000000"})~");
		holds(test, "cbor", "c34141", R"~({"tag":3,"value":"0x41"})~");
		holds(test, "cbor", "c25f41414142ff", R"~({"tag":2,"value":"0x4142"})~");
		holds(test, "cbor", "82c241414142", R"([{"tag":2,"value":"0x41"},"B"])");
		holds(test, "msgpack", "d6ff5e0b6100", R"~({"extension":-1,"data":"0x5e0b6100"})~");
		holds(test, "msgpack", "d6ff41414141", R"~({"extension":-1,"data":"0x41414141"})~");
	}

	void simpleValues(testCase& test) {
		holds(test, "cbor", "f0", "\"simple(16)\"");
		holds(test, "cbor", "f8ff", "\"simple(255)\"");
		holds(test, "cbor", "820af0", "[10,\"simple(16)\"]");
		for(const char* broken : {"f814", "f8", "fc"}) {
			test.answers(std::string("no value: ") + broken, test.ft({"decode", "--as", "hex,cbor", broken}), 1,
				"not valid cbor");
		}
	}

	const testGroup GROUP("decode", {{"keys that look alike", keysThatLookAlike},
		{"properties of one name", propertiesOfOneName}, {"bytes and texts", bytesAndTexts},
		{"numbers in bytes", numbersInBytes}, {"simple values", simpleValues}});
}
