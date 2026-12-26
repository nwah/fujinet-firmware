#include "XMLParser.h"

fujiError_t XMLParser::write(std::string &buffer)
{
    return FUJI_ERROR::UNSPECIFIED;
}

off_t XMLParser::seek(off_t offset, int whence)
{
    return -1;
}

error_is_true XMLParser::setQuery(const std::string &query)
{
    respondToQuery(_xml, query);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true XMLParser::parse()
{
    bool ok = _xml.parse();

    _parseError = ok ? NDEV_STATUS::SUCCESS : NDEV_STATUS::GENERAL;
    RETURN_ERROR_IF(!ok);
}

error_is_true XMLParser::setQueryParam(uint8_t param)
{
    _xml.setQueryParam(param);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true XMLParser::setLineEnding(const std::string &eol)
{
    _lineEnding = eol;
    RETURN_SUCCESS_AS_FALSE();
}
