#ifndef NPARSER_H
#define NPARSER_H

#include "Protocol.h"
#include "NResponseBuffer.h"
#include "bus.h"

#include <cstring>
#include <memory>
#include <optional>

class NParser
{
protected:
    NetworkProtocol *_protocol = nullptr;

    // The device's response, which a query fills.
    NResponseBuffer &_response;

    // Last parse() result, so STATUS can say why the channel is empty. Set by each parse().
    nDevStatus_t _parseError = NDEV_STATUS::SUCCESS;

    // The parser whose query value this one parses; destroyed with this one.
    std::unique_ptr<NParser> _outer;

    // Ends each query value; document parsers only.
    std::string _lineEnding = SYSTEM_BUS.nativeEOL();

    // What query values are converted to; unset, they are returned as the bus's text.
    std::optional<CHARSET> _charset;

    // The line ending and flags a document wrapper builds a query value with.
    std::string documentLineEnding() const;
    uint8_t documentQueryFlags(uint8_t queryParam) const;
    // Converts a query value to what the host reads.
    std::string encodeQueryText(const std::string &text) const;

    // Puts the value of a query on an FNJSON, FNXML or FNHTML document in the response.
    template <typename Document>
    void respondToQuery(Document &document, const std::string &query)
    {
        uint8_t queryParam = document.queryParam();

        document.setLineEnding(documentLineEnding());
        document.setReadQuery(query, documentQueryFlags(queryParam));
        std::string buffer(document.available(), '\0');
        document.readValue(reinterpret_cast<uint8_t *>(buffer.data()), buffer.size());
        // setReadQuery() keeps the flags it is given.
        document.setQueryParam(queryParam);
        buffer.resize(strlen(buffer.c_str()));
        _response.set(encodeQueryText(buffer));
    }

public:
    NParser(NetworkProtocol *protocol, NResponseBuffer &response) : _protocol(protocol), _response(response) {}
    virtual ~NParser() = default;

    virtual fujiError_t read(std::string &buffer, size_t length);
    virtual fujiError_t write(std::string &buffer);
    virtual size_t available();
    virtual off_t seek(off_t offset, int whence);

    virtual error_is_true setQuery(const std::string &query);
    virtual error_is_true parse();
    virtual error_is_true setQueryParam(uint8_t param);
    virtual error_is_true setLineEnding(const std::string &eol);
    // Cancels and joins any background work; the protocol is free afterwards.
    virtual void stop() {}
    void setCharset(std::optional<CHARSET> charset) { _charset = charset; }

    virtual NetworkStatus status();
    // Set around a status() made by the interrupt poll, which must not start any work.
    virtual void setFromInterrupt(bool fromInterrupt);
    // Why the last parse() failed, or SUCCESS.
    nDevStatus_t parseError() const { return _parseError; }

    // The last query's value as it stands in the document; none before a query.
    virtual std::optional<std::string> rawValue() { return std::nullopt; }
    // Parse this on the next parse() instead of the protocol stream. Document parsers only.
    virtual error_is_true setDocument(std::string document) { RETURN_ERROR_AS_TRUE(); }

    void setOuter(std::unique_ptr<NParser> outer) { _outer = std::move(outer); }
    NParser *outer() const { return _outer.get(); }
    std::unique_ptr<NParser> takeOuter() { return std::move(_outer); }
};

// Bound after a failed OPEN in place of the protocol, so STATUS can report why.
class NErrorParser : public NParser
{
    nDevStatus_t _error;

public:
    NErrorParser(nDevStatus_t error, NResponseBuffer &response) : NParser(nullptr, response), _error(error) {}

    fujiError_t read(std::string &, size_t) override { return FUJI_ERROR::UNSPECIFIED; }
    fujiError_t write(std::string &) override { return FUJI_ERROR::UNSPECIFIED; }
    size_t available() override { return 0; }
    off_t seek(off_t, int) override { return -1; }
    error_is_true setLineEnding(const std::string &) override { RETURN_ERROR_AS_TRUE(); }

    NetworkStatus status() override
    {
        NetworkStatus ns;
        ns.error = _error;
        return ns;
    }
};

#endif /* NPARSER_H */
