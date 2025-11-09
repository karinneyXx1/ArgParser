#pragma once

#include <cstdbool>
#include <cstddef>

namespace nargparse {

enum ArgType { ARG_INT, ARG_FLOAT, ARG_STRING, ARG_FLAG };

enum Nargs {
  kNargsOptional,
  kNargsRequired,
  kNargsZeroOrMore,
  kNargsOneOrMore
};

typedef bool (*ValidateInt)(const int&);
typedef bool (*ValidateFloat)(const float&);
typedef bool (*ValidateString)(const char* const&);

struct ArgumentParserImpl;
typedef ArgumentParserImpl* ArgumentParser;

ArgumentParser CreateParser(const char* program_name, size_t max_arg_len = 0);

void FreeParser(ArgumentParser& parser);
void FreeParser(std::nullptr_t);

bool AddFlag(ArgumentParser parser, const char* short_name,
             const char* long_name, bool* dest, const char* description,
             bool default_value = false);

bool AddArgumentCommon(ArgumentParser parser, const char* short_name,
                       const char* long_name, void* dest,
                       const char* description, Nargs nargs, ArgType type,
                       void* validate, const char* err_msg);

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, int* dest, const char* description,
                 Nargs nargs = kNargsOptional, ValidateInt validate = nullptr,
                 const char* err_msg = nullptr);

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, float* dest, const char* description,
                 Nargs nargs = kNargsOptional, ValidateFloat validate = nullptr,
                 const char* err_msg = nullptr);

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, char* dest, const char* description,
                 Nargs nargs = kNargsOptional,
                 ValidateString validate = nullptr,
                 const char* err_msg = nullptr);

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, char (*dest)[128],
                 const char* description, Nargs nargs = kNargsOptional,
                 ValidateString validate = nullptr,
                 const char* err_msg = nullptr);

bool AddArgument(ArgumentParser parser, int* dest, const char* description,
                 Nargs nargs = kNargsRequired, ValidateInt validate = nullptr,
                 const char* err_msg = nullptr);

bool AddArgument(ArgumentParser parser, float* dest, const char* description,
                 Nargs nargs = kNargsRequired, ValidateFloat validate = nullptr,
                 const char* err_msg = nullptr);

bool AddArgument(ArgumentParser parser, char (*dest)[128],
                 const char* description, Nargs nargs = kNargsRequired,
                 ValidateString validate = nullptr,
                 const char* err_msg = nullptr);

bool AddArgument(ArgumentParser parser, char* dest, const char* description,
                 Nargs nargs = kNargsRequired,
                 ValidateString validate = nullptr,
                 const char* err_msg = nullptr);

void AddHelp(ArgumentParser parser);

bool Parse(ArgumentParser parser, int argc, const char** argv);

int GetRepeatedCount(ArgumentParser parser, const char* name);

bool GetRepeated(ArgumentParser parser, const char* name, int index,
                 void* out_value);

void PrintHelp(ArgumentParser parser);

}  // namespace nargparse
