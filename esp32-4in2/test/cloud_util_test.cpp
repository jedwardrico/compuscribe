#include "cloud_util.h"
#include <stdio.h>

static int fails = 0;
#define CHECK_EQ(a, b) do { std::string _a = (a), _b = (b); if (_a != _b) { printf("FAIL line %d: %s\n  got      [%s]\n  expected [%s]\n", __LINE__, #a, _a.c_str(), _b.c_str()); fails++; } } while (0)
using namespace cloudutil;

int main() {
  CHECK_EQ(urlEncode("a b.md"), "a%20b.md");
  CHECK_EQ(urlEncode("x/y?z=1&~-_."), "x%2Fy%3Fz%3D1%26~-_.");
  CHECK_EQ(urlEncode("caf\xc3\xa9"), "caf%C3%A9");

  CHECK_EQ(Form().add("grant_type", "refresh_token").add("refresh_token", "1//a+b/c=").str(),
           "grant_type=refresh_token&refresh_token=1%2F%2Fa%2Bb%2Fc%3D");

  CHECK_EQ(jsonEscape("a\"b\\c\n"), "a\\\"b\\\\c\\n");
  CHECK_EQ(jsonEscape("caf\xc3\xa9"), "caf\\u00e9");
  CHECK_EQ(jsonEscape("\xf0\x9f\x98\x80"), "\\ud83d\\ude00");          // U+1F600
  CHECK_EQ(jsonEscape("\xe2\x82\xac"), "\\u20ac");                      // euro sign
  CHECK_EQ(jsonEscape("bad\xff" "x"), "bad\\ufffdx");
  CHECK_EQ(jsonEscape(std::string("a\x01", 2)), "a\\u0001");

  const char *tok = "{\n  \"access_token\": \"ya29.a0\\/Af_x\",\n  \"expires_in\": 3599,\n  \"token_type\": \"Bearer\"\n}";
  CHECK_EQ(jsonString(tok, "access_token"), "ya29.a0/Af_x");
  CHECK_EQ(jsonString(tok, "expires_in"), "");          // a number, not a string
  CHECK_EQ(jsonString(tok, "missing"), "");
  CHECK_EQ(jsonString("{\"files\":[{\"id\":\"1AbC\",\"name\":\"CompuScribe\"}]}", "id"), "1AbC");
  CHECK_EQ(jsonString("{\"files\":[]}", "id"), "");
  // a value equal to the key name is not mistaken for the key
  CHECK_EQ(jsonString("{\"a\":\"id\",\"id\":\"real\"}", "id"), "real");
  CHECK_EQ(jsonString("{\"n\":\"q\\\"x\\u00e9\\ud83d\\ude00\"}", "n"), "q\"x\xc3\xa9\xf0\x9f\x98\x80");
  CHECK_EQ(jsonString("{\"error\":\"invalid_grant\",\"error_description\":\"Token has been expired or revoked.\"}", "error"),
           "invalid_grant");
  CHECK_EQ(jsonString("{\"k\":\"unterminated", "k"), "unterminated");
  CHECK_EQ(jsonString("", "k"), "");

  CHECK_EQ(driveQuote("it's a\\b"), "it\\'s a\\\\b");

  CHECK_EQ(driveMultipart("BND", "{\"name\":\"a.md\"}", "text/markdown", "hello"),
           "--BND\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n{\"name\":\"a.md\"}\r\n"
           "--BND\r\nContent-Type: text/markdown\r\n\r\nhello\r\n--BND--");

  if (fails) { printf("%d failure(s)\n", fails); return 1; }
  printf("cloud util: OK\n");
  return 0;
}
