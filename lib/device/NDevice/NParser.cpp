#include "NParser.h"

#include "../../charset/transcoder.h"
#include "../../fntext/fn_query_flags.h"
#include "../../fntext/fn_sanitize.h"

namespace {

// Converts UTF-8 text line by line. lineEnding's bytes go in as they are, as they need
// not be valid in the charset.
std::string transcode_lines(const std::string &text, CHARSET charset,
                            const std::string &lineEnding)
{
    const Transcoder transcoder(CHARSET::UTF8, charset);
    std::string out;
    size_t start = 0;

    for (size_t end = text.find('\n'); end != std::string::npos; end = text.find('\n', start))
    {
        size_t length = end - start;
        if (length > 0 && text[end - 1] == '\r')
            length--;
        out += transcoder.transcode(text.substr(start, length));
        out += lineEnding;
        start = end + 1;
    }
    out += transcoder.transcode(text.substr(start));
    return out;
}

} // namespace

std::string NParser::documentLineEnding() const
{
    return _charset ? "\n" : _lineEnding;
}

// A charset replaces the character remaps and output modes.
uint8_t NParser::documentQueryFlags(uint8_t queryParam) const
{
    return _charset ? queryParam & FN_QUERY_DELETE_SGML_TAGS : queryParam;
}

std::string NParser::encodeQueryText(const std::string &text) const
{
    if (!_charset)
        return SYSTEM_BUS.unicodeTextToNative(text);
    return transcode_lines(fn_decode_entities(text), *_charset, _lineEnding);
}

fujiError_t NParser::read(std::string &buffer, size_t length)
{
    fujiError_t err = _protocol->read(length);
    if (err != FUJI_ERROR::NONE)
        return err;
    // The protocol can leave fewer bytes than asked for (translation folds CR/LF).
    buffer.assign(*_protocol->receiveBuffer, 0, std::min(length, _protocol->receiveBuffer->size()));
    _protocol->receiveBuffer->erase(0, buffer.size());
    return err;
}

fujiError_t NParser::write(std::string &buffer)
{
    fujiError_t err;

    std::string_view view(reinterpret_cast<const char*>(buffer.data()), buffer.size());
    *_protocol->transmitBuffer += view;
    return _protocol->write(view.size());
}

size_t NParser::available()
{
    // A parser set before OPEN has no protocol yet.
    if (_protocol == nullptr)
        return 0;
    return _protocol->available();
}

off_t NParser::seek(off_t offset, int whence)
{
    return _protocol->seek(offset, whence);
}

error_is_true NParser::setQuery(const std::string &query)
{
    // Nothing to parse, this is an error
    RETURN_ERROR_AS_TRUE();
}

error_is_true NParser::parse()
{
    // Nothing to parse, this is an error
    RETURN_ERROR_AS_TRUE();
}

NetworkStatus NParser::status()
{
    NetworkStatus ns;

    if (_protocol == nullptr)
    {
        ns.error = NDEV_STATUS::NOT_CONNECTED;
        return ns;
    }
    _protocol->status(&ns);
    if (_parseError != NDEV_STATUS::SUCCESS)
        ns.error = _parseError;
    return ns;
}

void NParser::setFromInterrupt(bool fromInterrupt)
{
    if (_protocol != nullptr)
        _protocol->fromInterrupt = fromInterrupt;
}

error_is_true NParser::setQueryParam(uint8_t param)
{
    RETURN_ERROR_AS_TRUE();
}

error_is_true NParser::setLineEnding(const std::string &eol)
{
    _protocol->setLineEnding(eol);
    RETURN_SUCCESS_AS_FALSE();
}
