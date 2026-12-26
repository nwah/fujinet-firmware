#include "JSONParser.h"

fujiError_t JSONParser::write(std::string &buffer)
{
    return FUJI_ERROR::UNSPECIFIED;
}

off_t JSONParser::seek(off_t offset, int whence)
{
    return -1;
}

error_is_true JSONParser::setQuery(const std::string &query)
{
    respondToQuery(_json, query);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true JSONParser::parse()
{
    bool ok = _json.parse();

    _parseError = ok ? NDEV_STATUS::SUCCESS : NDEV_STATUS::COULD_NOT_PARSE_JSON;
    RETURN_ERROR_IF(!ok);
}

error_is_true JSONParser::setQueryParam(uint8_t param)
{
    _json.setQueryParam(param);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true JSONParser::setLineEnding(const std::string &eol)
{
    _lineEnding = eol;
    RETURN_SUCCESS_AS_FALSE();
}
