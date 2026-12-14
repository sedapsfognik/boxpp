#pragma once

#include <map>
#include <string>

/// One request as the generated client sent it to the transport.
struct RecordedRequest
{
  std::string method                         = {};
  std::string url                            = {};
  std::string body                           = {};
  std::string contentType                    = {};
  std::map<std::string, std::string> headers = {};
};
