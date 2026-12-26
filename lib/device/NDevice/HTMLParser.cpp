#include "HTMLParser.h"

fujiError_t HTMLParser::write(std::string &buffer)
{
    return FUJI_ERROR::UNSPECIFIED;
}

off_t HTMLParser::seek(off_t offset, int whence)
{
    return -1;
}

error_is_true HTMLParser::setQuery(const std::string &query)
{
    respondToQuery(_html, query);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true HTMLParser::parse()
{
    bool ok = _html.parse();

    _parseError = ok ? NDEV_STATUS::SUCCESS : NDEV_STATUS::GENERAL;
    RETURN_ERROR_IF(!ok);
}

error_is_true HTMLParser::setQueryParam(uint8_t param)
{
    _html.setQueryParam(param);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true HTMLParser::setLineEnding(const std::string &eol)
{
    _lineEnding = eol;
    RETURN_SUCCESS_AS_FALSE();
}
