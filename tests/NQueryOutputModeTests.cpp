#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "sio/sioNetwork.h"

#include "NParser.h"
#include "XMLParser.h"
#include "JSONParser.h"
#include "fnConfig.h"
#include "fntext/fn_query_flags.h"

systemBus SYSTEM_BUS;

// fnjson.cpp only reads the JSON logging flag, which is off by default.
fnConfig Config;
fnConfig::fnConfig() {}

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

namespace {

// A feed with the things an 8-bit host chokes on: curly quotes, an em dash, a
// named entity, a numeric reference, and a namespaced element.
const char *kFeed =
    "<?xml version=\"1.0\"?>\n"
    "<rss xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
    "<channel>"
    "<item><title>Caf\xc3\xa9 \xe2\x80\x94 R&amp;D&#8217;s \xe2\x80\x9c" "best" "\xe2\x80\x9d</title></item>"
    "<item><title>Second</title></item>"
    "<item><title>Third</title></item>"
    "<dc:creator>Ann</dc:creator>"
    "</channel></rss>";

// Serves a canned document to the parser, one read at a time, the way a real
// protocol drains a socket.
class CannedProtocol : public NetworkProtocol
{
public:
    CannedProtocol(std::string *rx, std::string *tx, std::string *sp, const char *body)
        : NetworkProtocol(rx, tx, sp), _body(body)
    {
        receiveBuffer = rx;
        transmitBuffer = tx;
    }

    fujiError_t read(unsigned short len) override
    {
        size_t n = std::min((size_t) len, _body.size() - _pos);
        receiveBuffer->append(_body, _pos, n);
        _pos += n;
        return FUJI_ERROR::NONE;
    }

    fujiError_t status(NetworkStatus *s) override
    {
        s->connected = _pos < _body.size();
        s->error = NDEV_STATUS::SUCCESS;
        return FUJI_ERROR::NONE;
    }

    size_t available() override { return _body.size() - _pos; }

private:
    std::string _body;
    size_t _pos = 0;
};

// Drives one query the way the device does: NET_SET_PARAMETER, then NET_QUERY,
// then read what landed in the response.
std::string query(XMLParser &p, NResponseBuffer &response, const std::string &path, uint8_t flags)
{
    p.setQueryParam(flags);
    p.setQuery(path);
    return response.read(response.available());
}

// A whole session against the canned feed. Repeating a path advances the match
// index, so comparing two output modes needs a session each, not two queries.
struct Session
{
    std::string rx, tx, sp;
    CannedProtocol proto;
    NResponseBuffer response;
    XMLParser parser;

    explicit Session(const char *body = kFeed)
        : proto(&rx, &tx, &sp, body), parser(&proto, response) {}

    std::string query(const std::string &path, uint8_t flags)
    {
        return ::query(parser, response, path, flags);
    }
};

} // namespace

TEST_CASE("verbatim is the default and hands back the document's own bytes")
{
    Session s;
    REQUIRE(s.parser.parse().is_success());

    std::string raw = s.query("/rss/channel/item[1]/title", FN_QUERY_OUTPUT_VERBATIM);
    CHECK(raw.find("Caf\xc3\xa9") != std::string::npos);  // UTF-8 e-acute survives
    CHECK(raw.find("\xe2\x80\x94") != std::string::npos); // em dash survives
    CHECK(raw.find("R&D") != std::string::npos);          // tinyxml2 decoded &amp;
}

TEST_CASE("the ASCII flag survives setQuery and reaches the output")
{
    Session s;
    REQUIRE(s.parser.parse().is_success());

    // This is the assert that fails if setQuery() ever goes back to passing a
    // hardcoded 0 into setReadQuery() and wiping the flags.
    std::string ascii = s.query("/rss/channel/item[1]/title", FN_QUERY_OUTPUT_ASCII);
    CHECK(ascii.find("Cafe ") != std::string::npos);
    CHECK(ascii.find("--") != std::string::npos);
    CHECK(ascii.find("R&D's \"best\"") != std::string::npos);
    const std::string eol = SYSTEM_BUS.nativeEOL();
    for (unsigned char c : ascii)
        CHECK(((c >= 0x20 && c <= 0x7E) || eol.find(c) != std::string::npos));
}

TEST_CASE("repeating a query walks to the next match and then runs out")
{
    Session s;
    REQUIRE(s.parser.parse().is_success());

    CHECK(s.query("//item/title", 0).find("Caf") != std::string::npos);
    CHECK(s.query("//item/title", 0).find("Second") != std::string::npos);
    CHECK(s.query("//item/title", 0).find("Third") != std::string::npos);
    CHECK(s.query("//item/title", 0).empty());

    // A different path restarts iteration rather than continuing it.
    CHECK(s.query("//dc:creator", 0).find("Ann") != std::string::npos);
    // ... and a bare local name still finds the prefixed element.
    CHECK(s.query("//creator", 0).find("Ann") != std::string::npos);
}

TEST_CASE("a malformed document reports a parse error rather than an empty channel")
{
    Session s("<rss><channel><item>unclosed");

    CHECK(s.parser.parse().is_error());
}

TEST_CASE("only the defined query flags are accepted")
{
    CHECK(fn_query_param_is_valid(FN_QUERY_OUTPUT_VERBATIM));
    CHECK(fn_query_param_is_valid(FN_QUERY_OUTPUT_ASCII));
    CHECK(fn_query_param_is_valid(FN_QUERY_REMAP_CHARS | FN_QUERY_REMAP_ATASCII_INTERNATIONAL));
    CHECK(fn_query_param_is_valid(FN_QUERY_DELETE_SGML_TAGS)); // 0x04, rejected before
    CHECK(fn_query_param_is_valid(FN_QUERY_DELETE_SGML_TAGS | FN_QUERY_OUTPUT_ASCII));

    CHECK_FALSE(fn_query_param_is_valid(0x08)); // unassigned low-nibble bit
    CHECK_FALSE(fn_query_param_is_valid(0x20)); // reserved output mode
    CHECK_FALSE(fn_query_param_is_valid(0x30)); // reserved output mode
    CHECK_FALSE(fn_query_param_is_valid(0x40)); // above the field
}

TEST_CASE("the remap flag converts every occurrence of a character, not just the first")
{
    Session session("<r><t>M\xc3\xbcller \xc3\xbc" "ber</t></r>");
    REQUIRE(session.parser.parse().is_success());

    std::string remapped = session.query("/r/t", FN_QUERY_REMAP_CHARS);
    CHECK(remapped.find("Mueller ueber") != std::string::npos);
}

namespace {

// Every printable ASCII character, 0x20 to 0x7E.
std::string printable_ascii()
{
    std::string out;
    for (char chr = 0x20; chr <= 0x7E; chr++)
        out += chr;
    return out;
}

std::string escape_xml(const std::string &text)
{
    std::string out;
    for (char chr : text)
    {
        if (chr == '&')
            out += "&amp;";
        else if (chr == '<')
            out += "&lt;";
        else if (chr == '>')
            out += "&gt;";
        else
            out += chr;
    }
    return out;
}

// M-u-umlaut-ller, e-acute, n-tilde, curly quotes, and U-circumflex (C3 9B).
const std::string kMixedText =
    "[" + printable_ascii() + "]\t\nM\xc3\xbc" "ller \xc3\xa9 \xc3\xb1 "
    "\xe2\x80\x9c" "q\xe2\x80\x9d \xe2\x80\x98" "s\xe2\x80\x99 \xc3\x9b";

// The value of /r/t in a document holding `text`, as the host reads it.
std::string query_value(const std::string &text, uint8_t flags,
                        const char *line_ending = nullptr,
                        std::optional<CHARSET> charset = std::nullopt)
{
    const std::string body = "<r><t>" + escape_xml(text) + "</t></r>";
    Session session(body.c_str());
    REQUIRE(session.parser.parse().is_success());
    if (line_ending != nullptr)
        REQUIRE(session.parser.setLineEnding(line_ending).is_success());
    session.parser.setCharset(charset);
    return session.query("/r/t", flags);
}

std::string charset_value(const std::string &text, CHARSET charset, uint8_t flags = 0,
                          const char *line_ending = nullptr)
{
    return query_value(text, flags, line_ending, charset);
}

} // namespace

TEST_CASE("output without a charset is pinned byte for byte")
{
    const std::string head = "[" + printable_ascii() + "]";
    // Curly quotes and U-circumflex as they came in, then the EOL.
    const std::string quotes = " \xe2\x80\x9c" "q\xe2\x80\x9d "
                               "\xe2\x80\x98" "s\xe2\x80\x99 \xc3\x9b\x9b";

    const std::string verbatim =
        head + "\t\nM\xc3\xbc" "ller \xc3\xa9 \xc3\xb1" + quotes;
    CHECK(query_value(kMixedText, 0x00) == verbatim);
    // The international bit alone changes nothing.
    CHECK(query_value(kMixedText, 0x02) == verbatim);

    CHECK(query_value(kMixedText, 0x01) == head + "\t\nMueller e \xc3\xb1" + quotes);
    CHECK(query_value(kMixedText, 0x03) == head + "\t\nM\x0a" "ller \x14 \x16" + quotes);

    const std::string ascii = head + "  Muller e n \"q\" 's' U\x9b";
    CHECK(query_value(kMixedText, 0x10) == ascii);
    CHECK(query_value(kMixedText, 0x11) == ascii);
    CHECK(query_value(kMixedText, 0x13) == ascii);
}

TEST_CASE("a query value is returned in the charset that is set")
{
    const std::string head = "[" + printable_ascii() + "]";

    CHECK(charset_value(kMixedText, CHARSET::ATASCII) ==
          head + " \x9bMuller e n \"q\" 's' U\x9b");
    CHECK(charset_value(kMixedText, CHARSET::ATASCII_INTL) ==
          head + " \x9bM\x0a" "ller \x14 \x16 \"q\" 's' U\x9b");
    // ASCII has a tab. The Atari's EOL is not ASCII, and is not converted.
    CHECK(charset_value(kMixedText, CHARSET::ASCII) ==
          head + "\t\x9bMuller e n \"q\" 's' U\x9b");
    CHECK(charset_value("\xc3\xa9", CHARSET::UTF8) == "\xc3\xa9\x9b");
}

TEST_CASE("a charset replaces the remap flags and output modes")
{
    const std::string plain = charset_value(kMixedText, CHARSET::ATASCII);

    for (uint8_t flags : {0x01, 0x02, 0x03, 0x10, 0x13})
        CHECK(charset_value(kMixedText, CHARSET::ATASCII, flags) == plain);
}

TEST_CASE("a value in a charset has its entities decoded")
{
    CHECK(charset_value("&amp; &#233; &eacute;", CHARSET::ATASCII) == "& e e\x9b");
}

TEST_CASE("line breaks inside a value become the line ending")
{
    // Entities, as the XML reader turns a literal CRLF into LF itself.
    CHECK(charset_value("a\nb&#13;&#10;c&#10;", CHARSET::ATASCII) ==
          "a\x9b" "b\x9b" "c\x9b\x9b");
    CHECK(charset_value("a\nb", CHARSET::ATASCII, 0, "\r\n") == "a\r\nb\r\n");
    CHECK(charset_value("a\nb", CHARSET::ASCII, 0, "\x8d") == "a\x8d" "b\x8d");
}

TEST_CASE("a line ending set on the parser ends the value with or without a charset")
{
    for (const char *line_ending : {"|", "\r", "\r\n", "\x8d"})
    {
        const std::string expected = std::string("ab") + line_ending;
        CHECK(query_value("ab", 0, line_ending) == expected);
        CHECK(charset_value("ab", CHARSET::ATASCII, 0, line_ending) == expected);
    }
}

TEST_CASE("a charset value may hold a zero byte")
{
    // a-acute is byte 0 of the international font.
    CHECK(charset_value("a\xc3\xa1" "b", CHARSET::ATASCII_INTL) ==
          std::string("a\0b\x9b", 4));
}

TEST_CASE("clearing the charset brings back the output of the flags set before")
{
    Session session("<r><t>M\xc3\xbc" "ller</t></r>");
    REQUIRE(session.parser.parse().is_success());
    REQUIRE(session.parser.setQueryParam(FN_QUERY_REMAP_CHARS).is_success());

    auto value_of = [&session](const char *path)
    {
        REQUIRE(session.parser.setQuery(path).is_success());
        return session.response.read(session.response.available());
    };

    // Each path differs from the one before, so each query finds the first match.
    session.parser.setCharset(CHARSET::ATASCII);
    CHECK(value_of("/r/t") == "Muller\x9b");
    session.parser.setCharset(std::nullopt);
    CHECK(value_of("//t") == "Mueller\x9b");
}

namespace {

// The value of /t in a JSON document, as the host reads it.
std::string json_value(const char *body, uint8_t flags, std::optional<CHARSET> charset)
{
    std::string rx, tx, special;
    CannedProtocol protocol(&rx, &tx, &special, body);
    NResponseBuffer response;
    JSONParser parser(&protocol, response);
    REQUIRE(parser.parse().is_success());
    REQUIRE(parser.setQueryParam(flags).is_success());
    parser.setCharset(charset);
    REQUIRE(parser.setQuery("/t").is_success());
    return response.read(response.available());
}

} // namespace

TEST_CASE("a JSON value is returned in the charset that is set")
{
    const char *body = "{\"t\":[\"<b>M\xc3\xbc</b>\\r\\n&amp;\",7]}";

    CHECK(json_value(body, FN_QUERY_OUTPUT_ASCII, CHARSET::ATASCII_INTL) ==
          "<b>M\x0a</b>\x9b&\x9b" "7\x9b");
    CHECK(json_value(body, FN_QUERY_DELETE_SGML_TAGS, CHARSET::ATASCII_INTL) ==
          "M\x0a\x9b&\x9b" "7\x9b");
    CHECK(json_value(body, 0, std::nullopt) == "<b>M\xc3\xbc</b>\r\n&amp;\x9b" "7\x9b");
}

// ----------------------------------------------------------------------------
// Link stubs. Only XMLParser, JSONParser, NParser and the fnjson/fnxml/fntext/charset
// libraries are compiled into this target; everything the bus headers drag in behind them is
// satisfied here, the same way sioNetwork-DSTATS-test.cpp does it.
// ----------------------------------------------------------------------------

#ifdef ITS_A_UNIX_SYSTEM_I_KNOW_THIS
void TTYChannel::updateFIFO() {}
size_t TTYChannel::dataOut(const void *buffer, size_t length) { (void)buffer; (void)length; return 0; }
void TTYChannel::end() {}
void TTYChannel::flushOutput() {}
void TTYChannel::setBaudrate(uint32_t baud) { (void)baud; }
bool TTYChannel::getDTR() { return false; }
void TTYChannel::setDSR(bool state) { (void)state; }
bool TTYChannel::getRTS() { return false; }
void TTYChannel::setCTS(bool state) { (void)state; }
bool TTYChannel::getDCD() { return false; }
bool TTYChannel::getRI() { return false; }
#endif /* ITS_A_UNIX_SYSTEM_I_KNOW_THIS */

#ifdef HELLO_IM_A_PC
void COMChannel::updateFIFO() {}
size_t COMChannel::dataOut(const void *buffer, size_t length) { (void)buffer; (void)length; return 0; }
void COMChannel::end() {}
void COMChannel::flushOutput() {}
void COMChannel::setBaudrate(uint32_t baud) { (void)baud; }
bool COMChannel::getDTR() { return false; }
void COMChannel::setDSR(bool state) { (void)state; }
bool COMChannel::getRTS() { return false; }
void COMChannel::setCTS(bool state) { (void)state; }
bool COMChannel::getDCD() { return false; }
bool COMChannel::getRI() { return false; }
#endif /* HELLO_IM_A_PC */

NetSIO::NetSIO()
    : _ip(0), _port(0), _baud(0), _baud_peer(0), _fd(-1),
      _initialized(false), _command_asserted(false), _motor_asserted(false),
      _sync_request_num(-1), _sync_ack_byte(0), _sync_write_size(0),
      _errcount(0), _resume_time(0), _alive_time(0), _alive_request(0),
      _credit(0)
{
}
NetSIO::~NetSIO() {}
void NetSIO::updateFIFO() {}
size_t NetSIO::dataOut(const void *buffer, size_t length) { (void)buffer; (void)length; return 0; }
void NetSIO::end() {}
void NetSIO::flushOutput() {}
void NetSIO::setBaudrate(uint32_t baud) { (void)baud; }

void virtualDevice::sio_high_speed() {}

void systemBus::setFuji(fujiDevice *) {}
void systemBus::transaction_accept(transState_t expectMoreData) {}
void systemBus::transaction_success() {}
void systemBus::transaction_error() {}
size_result_t systemBus::transaction_get(void *data, size_t len) { RETURN_SIZE_ERROR(); }
void systemBus::transaction_send(const void *data, size_t len, bool is_error) {}
void systemBus::addDevice(virtualDevice *pDevice, fujiDeviceID_t device_id) {}
std::string SystemBusBase::nativeTextToUnicode(const std::string &native) { return native; }
std::string SystemBusBase::unicodeTextToNative(const std::string &unicode) { return unicode; }

void DaisyChain::addDevice(virtualDevice *newDev, fujiDeviceID_t fujiID) {}
void DaisyChain::assignFujiIDToDevice(virtualDevice *device, fujiDeviceID_t fujiID) {}

// CannedProtocol overrides read/status/available; the rest of the base is inert.
NetworkProtocol::NetworkProtocol(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf) {}
NetworkProtocol::~NetworkProtocol() {}
fujiError_t NetworkProtocol::open(PeoplesUrlParser *urlParser, fileAccessMode_t access, netProtoTranslation_t translate)
{
    (void)urlParser; (void)access; (void)translate;
    return FUJI_ERROR::NONE;
}
fujiError_t NetworkProtocol::close() { return FUJI_ERROR::NONE; }
void NetworkProtocol::errno_to_error() {}
fujiError_t NetworkProtocol::read(unsigned short len) { (void)len; return FUJI_ERROR::NONE; }
fujiError_t NetworkProtocol::status(NetworkStatus *status) { (void)status; return FUJI_ERROR::NONE; }
