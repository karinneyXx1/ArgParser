#include "argparser.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace nargparse {

struct ArgumentSpec {
  const char* short_name;
  const char* long_name;
  const char* description;

  void* dest;
  ArgType type;
  Nargs nargs;

  void* validate;
  const char* err_msg;
  int count;
  bool is_flag;
  bool has_value;
  void* repeated_values;
  int repeated_capacity;
  int repeated_size;
};

struct ArgumentParserImpl {
  const char* program_name;
  size_t max_arg_len;

  ArgumentSpec* args;
  int args_capacity;
  int args_count;

  bool show_help;
};

// Вспомогательные функции

static bool IncreaseArgsCapacity(ArgumentParser parser) {
  if (parser->args_count < parser->args_capacity) {
    return true;
  }
  int new_capacity = 0;
  if (parser->args_capacity == 0) {
    new_capacity = 8;
  } else {
    new_capacity = parser->args_capacity * 2;
  }

  ArgumentSpec* new_args =
      (ArgumentSpec*)realloc(parser->args, new_capacity * sizeof(ArgumentSpec));
  if (!new_args) {
    return false;
  }
  for (int i = parser->args_capacity; i < new_capacity; ++i) {
    new_args[i].short_name = nullptr;
    new_args[i].long_name = nullptr;
    new_args[i].description = nullptr;
    new_args[i].dest = nullptr;
    new_args[i].type = kArgInt;
    new_args[i].nargs = kNargsRequired;
    new_args[i].validate = nullptr;
    new_args[i].err_msg = nullptr;
    new_args[i].count = 0;
    new_args[i].is_flag = false;
    new_args[i].has_value = false;
    new_args[i].repeated_values = nullptr;
    new_args[i].repeated_capacity = 0;
    new_args[i].repeated_size = 0;
  }

  parser->args = new_args;
  parser->args_capacity = new_capacity;
  return true;
}

static bool ParseIntValue(const char* str, int* result) {
  if (!str || !result) return false;
  while (*str == ' ') {
    str++;
  }
  if (*str == '\0') {
    return false;
  }
  bool negative = false;
  if (*str == '-') {
    negative = true;
    str++;
  } else if (*str == '+') {
    str++;
  }
  int value = 0;
  bool has_digits = false;
  while (*str != '\0') {
    if (*str >= '0' && *str <= '9') {
      has_digits = true;
      int digit = *str - '0';
      if (value * 10 > INT_MAX) {
        return false;
      }
      if (value == INT_MAX / 10 && digit > INT_MAX % 10) {
        return false;
      }
      value = value * 10 + digit;
      str++;
    } else if (*str == ' ') {
      str++;
      break;
    } else {
      return false;
    }
  }
  if (negative) {
    value = -value;
  }
  *result = value;
  return true;
}

static bool ParseFloatValue(const char* str, float* result) {
  if (!str || !result) {
    return false;
  }

  while (*str == ' ') {
    str++;
  }

  if (*str == '\0') return false;

  bool negative = false;
  if (*str == '-') {
    negative = true;
    str++;
  } else if (*str == '+') {
    str++;
  }

  int int_part = 0;
  bool has_digits = false;

  while (*str >= '0' && *str <= '9') {
    has_digits = true;
    int digit = *str - '0';
    int_part = int_part * 10 + digit;
    str++;
  }

  float fraction_part = 0.0f;
  float fraction_divisor = 10.0f;
  bool has_fraction = false;

  if (*str == '.') {
    str++;
    has_fraction = true;

    while (*str >= '0' && *str <= '9') {
      has_digits = true;
      int digit = *str - '0';
      fraction_part += digit / fraction_divisor;
      fraction_divisor *= 10.0f;
      str++;
    }
  }

  if (!has_digits) {
    return false;
  }

  float value = int_part + fraction_part;

  if (negative) {
    value = -value;
  }

  *result = value;
  return true;
}

static bool ParseValueByType(ArgumentParser parser, ArgumentSpec* spec,
                             const char* str, void* result) {
  switch (spec->type) {
    case kArgInt:
      return ParseIntValue(str, static_cast<int*>(result));
    case kArgFloat:
      return ParseFloatValue(str, static_cast<float*>(result));
    case kArgString: {
      size_t arg_len = strlen(str);
      if (arg_len >= parser->max_arg_len) return false;
      char* dest = static_cast<char*>(result);
      strncpy(dest, str, parser->max_arg_len - 1);
      dest[parser->max_arg_len - 1] = '\0';
      return true;
    }
    default:
      return false;
  }
}

static bool ValidateValueByType(ArgumentSpec* spec, void* value) {
  if (!spec->validate) return true;

  switch (spec->type) {
    case kArgInt:
      return ((ValidateInt)spec->validate)(*static_cast<int*>(value));
    case kArgFloat:
      return ((ValidateFloat)spec->validate)(*static_cast<float*>(value));
    case kArgString:
      return ((ValidateString)spec->validate)(static_cast<char*>(value));
    default:
      return false;
  }
}

static ArgumentSpec* FindArgument(ArgumentParser parser, const char* name) {
  if (!parser || !name) {
    return nullptr;
  }

  for (int i = 0; i < parser->args_count; ++i) {
    ArgumentSpec* arg = &parser->args[i];
    if ((arg->short_name && strcmp(name, arg->short_name) == 0) ||
        (arg->long_name && strcmp(name, arg->long_name) == 0)) {
      return arg;
    }
  }
  return nullptr;
}

static void ResetParserState(ArgumentParser parser) {
  if (!parser) return;

  for (int i = 0; i < parser->args_count; ++i) {
    ArgumentSpec* arg = &parser->args[i];
    arg->count = 0;
    arg->has_value = false;
    arg->repeated_size = 0;

    if (arg->repeated_values) {
      free(arg->repeated_values);
      arg->repeated_values = nullptr;
      arg->repeated_capacity = 0;
    }
  }
}

static ArgumentSpec* FindPositionalArgument(ArgumentParser parser, int index) {
  if (!parser) return nullptr;

  int positional_index = 0;
  for (int i = 0; i < parser->args_count; ++i) {
    ArgumentSpec* arg = &parser->args[i];
    if (!arg->short_name && !arg->long_name) {
      if (positional_index == index) {
        return arg;
      }
      positional_index++;
    }
  }
  return nullptr;
}

static bool IsNegativeNumber(const char* str) {
  if (!str || strlen(str) < 2) {
    return false;
  }

  if (str[0] != '-') {
    return false;
  }

  if (str[1] < '0' || str[1] > '9') {
    return false;
  }

  bool has_dot = false;
  for (int i = 1; str[i] != '\0'; i++) {
    if (str[i] == '.') {
      if (has_dot) {
        return false;
      }
      has_dot = true;
    } else if (str[i] < '0' || str[i] > '9') {
      return false;
    }
  }

  return true;
}

static bool AddToRepeatedValues(ArgumentParser parser, ArgumentSpec* spec,
                                const char* arg) {
  size_t element_size = 0;
  switch (spec->type) {
    case kArgInt:
      element_size = sizeof(int);
      break;
    case kArgFloat:
      element_size = sizeof(float);
      break;
    case kArgString:
      element_size = sizeof(char) * parser->max_arg_len;
      break;
    default:
      return false;
  }

  if (spec->repeated_size >= spec->repeated_capacity) {
    int new_capacity;
    if (spec->repeated_capacity == 0) {
      new_capacity = 8;
    } else {
      new_capacity = spec->repeated_capacity * 2;
    }

    void* new_values =
        realloc(spec->repeated_values, new_capacity * element_size);
    if (!new_values) return false;

    spec->repeated_values = new_values;
    spec->repeated_capacity = new_capacity;
  }

  char* byte_ptr = static_cast<char*>(spec->repeated_values);
  size_t offset_bytes = spec->repeated_size * element_size;
  void* current_element = byte_ptr + offset_bytes;

  if (!ParseValueByType(parser, spec, arg, current_element)) {
    memset(current_element, 0, element_size);
    return false;
  }

  if (!ValidateValueByType(spec, current_element)) {
    memset(current_element, 0, element_size);
    return false;
  }

  spec->repeated_size++;
  spec->count++;
  spec->has_value = true;
  return true;
}

static void CopyFirstValueToDest(ArgumentSpec* spec) {
  if (!spec || !spec->dest || spec->repeated_size == 0) return;

  switch (spec->type) {
    case kArgInt: {
      int* values = static_cast<int*>(spec->repeated_values);
      int* dest = static_cast<int*>(spec->dest);
      *dest = values[0];
      break;
    }
    case kArgFloat: {
      float* values = static_cast<float*>(spec->repeated_values);
      float* dest = static_cast<float*>(spec->dest);
      *dest = values[0];
      break;
    }
    case kArgString: {
      char* values = static_cast<char*>(spec->repeated_values);
      char* dest = static_cast<char*>(spec->dest);
      strcpy(dest, values);
      break;
    }
    default:
      break;
  }
}

static bool ProcessSingleValue(ArgumentParser parser, ArgumentSpec* spec,
                               const char* arg) {
  if (!spec || !spec->dest) return false;

  if (!ParseValueByType(parser, spec, arg, spec->dest)) {
    return false;
  }

  if (!ValidateValueByType(spec, spec->dest)) {
    return false;
  }

  spec->count++;
  spec->has_value = true;
  return true;
}

// проверяем что аргументы с kNargsRequired получили свое единственное значение
static bool CheckRequiredArguments(ArgumentParser parser) {
  if (!parser) return false;

  for (int i = 0; i < parser->args_count; ++i) {
    ArgumentSpec* arg = &parser->args[i];
    if (arg->nargs == kNargsOneOrMore) {
      if (arg->count == 0) {
        return false;
      }
    }
    if (!arg->is_flag && arg->nargs == kNargsRequired) {
      if (!arg->has_value && arg->count == 0) {
        return false;
      }
    }
    if (!arg->short_name && !arg->long_name && arg->nargs == kNargsRequired) {
      if (!arg->has_value && arg->count == 0) {
        return false;
      }
    }
  }

  return true;
}

static bool ProcessEqualsSyntax(ArgumentParser parser, const char* arg) {
  if (!parser || !arg) return false;

  const char* equals_pos = strchr(arg, '=');
  if (!equals_pos) {
    return false;
  }

  size_t name_len = equals_pos - arg;
  if (name_len == 0) {
    return false;
  }

  char* name = static_cast<char*>(malloc(name_len + 1));
  if (!name) {
    return false;
  }

  strncpy(name, arg, name_len);
  name[name_len] = '\0';

  ArgumentSpec* spec = FindArgument(parser, name);
  free(name);

  if (!spec) {
    return false;
  }

  if (spec->is_flag) {
    return false;
  }
  bool allows_multiple_values =
      (spec->nargs == kNargsOneOrMore || spec->nargs == kNargsZeroOrMore);
  if (spec->count > 0 && !spec->is_flag && !allows_multiple_values) {
    return false;
  }

  const char* value = equals_pos + 1;
  if (*value == '\0') {
    return false;
  }

  if (spec->type == kArgString) {
    size_t value_len = strlen(value);
    if (value_len >= parser->max_arg_len) {
      return false;
    }
  }

  if (spec->nargs == kNargsOneOrMore || spec->nargs == kNargsZeroOrMore) {
    if (!AddToRepeatedValues(parser, spec, value)) {
      return false;
    }
    if (spec->repeated_size == 1) {
      CopyFirstValueToDest(spec);
    }
    return true;
  } else {
    return ProcessSingleValue(parser, spec, value);
  }
}

static bool ProcessNegativeNumberAsPositional(ArgumentParser parser,
                                              const char* arg,
                                              size_t* positional_index) {
  ArgumentSpec* spec = FindPositionalArgument(parser, *positional_index);
  if (!spec) return false;

  if (spec->type != kArgInt && spec->type != kArgFloat) {
    return false;
  }

  if (!ProcessSingleValue(parser, spec, arg)) {
    return false;
  }

  (*positional_index)++;
  return true;
}

static bool ProcessFlagArgument(ArgumentSpec* spec, ArgumentParser parser) {
  bool* flag_dest = static_cast<bool*>(spec->dest);
  *flag_dest = true;
  spec->count++;
  spec->has_value = true;

  if (parser->show_help) {
    PrintHelp(parser);
  }
  return true;
}

// Создание и освобождение

ArgumentParser CreateParser(const char* program_name, size_t max_arg_len) {
  ArgumentParser parser = new ArgumentParserImpl();
  parser->program_name = program_name;
  parser->max_arg_len = max_arg_len;
  parser->args = nullptr;
  parser->args_capacity = 0;
  parser->args_count = 0;
  parser->show_help = false;

  if (!IncreaseArgsCapacity(parser)) {
    delete parser;
    return nullptr;
  }

  return parser;
}

void FreeParser(std::nullptr_t) {}

void FreeParser(ArgumentParser& parser) {
  if (!parser) {
    return;
  }
  if (parser->args) {
    for (int i = 0; i < parser->args_count; ++i) {
      ArgumentSpec* arg = &parser->args[i];
      if (arg->repeated_values) {
        free(arg->repeated_values);
        arg->repeated_values = nullptr;
      }
    }

    free(parser->args);
    parser->args = nullptr;
  }

  delete parser;
  parser = nullptr;
}

bool Parse(ArgumentParser parser, int argc, const char* argv[]) {
  if (!parser || argc < 1 || !argv) {
    return false;
  }
  ResetParserState(parser);
  parser->program_name = argv[0];

  size_t positional_index = 0;

  for (int i = 1; i < argc; i++) {
    const char* arg = argv[i];
    if (!arg) {
      continue;
    }
    if (arg[0] == '-') {
      if (IsNegativeNumber(arg)) {
        if (!ProcessNegativeNumberAsPositional(parser, arg,
                                               &positional_index)) {
          return false;
        }

      } else {
        if (ProcessEqualsSyntax(parser, arg)) {
          continue;
        }
        ArgumentSpec* spec = FindArgument(parser, arg);
        if (!spec) {
          return false;
        }
        if (spec->is_flag) {
          ProcessFlagArgument(spec, parser);
        } else {
          bool allows_multiple_values = (spec->nargs == kNargsOneOrMore ||
                                         spec->nargs == kNargsZeroOrMore);
          if (spec->count > 0 && !allows_multiple_values) {
            return false;
          }
          if (i + 1 >= argc) {
            return false;
          }
          const char* value = argv[i + 1];
          i++;

          if (spec->nargs == kNargsOneOrMore ||
              spec->nargs == kNargsZeroOrMore) {
            if (!AddToRepeatedValues(parser, spec, value)) {
              return false;
            }
            if (spec->repeated_size == 1) {
              CopyFirstValueToDest(spec);
            }
          } else {
            if (!ProcessSingleValue(parser, spec, value)) {
              return false;
            }
          }
        }
      }
    } else {
      // позиционный аргумент
      ArgumentSpec* spec = FindPositionalArgument(parser, positional_index);
      if (!spec) {
        return false;
      }

      if (spec->nargs == kNargsOneOrMore || spec->nargs == kNargsZeroOrMore) {
        if (!AddToRepeatedValues(parser, spec, arg)) {
          return false;
        }
        if (spec->repeated_size == 1) {
          CopyFirstValueToDest(spec);
        }
      } else {
        if (!ProcessSingleValue(parser, spec, arg)) {
          return false;
        }
        positional_index++;
      }
    }
  }

  return CheckRequiredArguments(parser);
}

int GetRepeatedCount(ArgumentParser parser, const char* name) {
  if (!parser || !name) return 0;
  for (int i = 0; i < parser->args_count; ++i) {
    ArgumentSpec* arg = &parser->args[i];
    if (arg->description && strcmp(name, arg->description) == 0) {
      return arg->repeated_size;
    }
  }
  return 0;
}

bool GetRepeated(ArgumentParser parser, const char* name, int index,
                 void* out_value) {
  if (!parser || !name || !out_value) {
    return false;
  }

  for (int i = 0; i < parser->args_count; ++i) {
    ArgumentSpec* arg = &parser->args[i];
    if (arg->description && strcmp(name, arg->description) == 0) {
      if (index < 0 || index >= arg->repeated_size) {
        return false;
      }
      switch (arg->type) {
        case kArgInt: {
          int* values = static_cast<int*>(arg->repeated_values);
          int* out_int = static_cast<int*>(out_value);
          *out_int = values[index];
          return true;
        }
        case kArgFloat: {
          float* values = static_cast<float*>(arg->repeated_values);
          float* out_float = static_cast<float*>(out_value);
          *out_float = values[index];
          return true;
        }
        case kArgString: {
          char* values = static_cast<char*>(arg->repeated_values);
          const char** out_str_ptr = static_cast<const char**>(out_value);
          *out_str_ptr = values + (index * parser->max_arg_len);
          return true;
        }
        default:
          return false;
      }
    }
  }
  return false;
}

bool AddFlag(ArgumentParser parser, const char* short_name,
             const char* long_name, bool* dest, const char* description,
             bool default_value) {
  if (!parser || !dest || !(IncreaseArgsCapacity(parser))) {
    return false;
  }
  *dest = default_value;
  ArgumentSpec* arg = &parser->args[parser->args_count];
  arg->short_name = short_name;
  arg->long_name = long_name;
  arg->description = description;
  arg->dest = dest;
  arg->type = kArgFlag;
  arg->nargs = kNargsRequired;
  arg->validate = nullptr;
  arg->err_msg = nullptr;
  arg->count = 0;
  arg->is_flag = true;
  arg->has_value = false;

  parser->args_count++;
  return true;
}

bool AddArgumentCommon(ArgumentParser parser, const char* short_name,
                       const char* long_name, void* dest,
                       const char* description, Nargs nargs, ArgType type,
                       void* validate, const char* err_msg) {
  if (!parser || !dest || !(IncreaseArgsCapacity(parser))) {
    return false;
  }

  ArgumentSpec* arg = &parser->args[parser->args_count];
  arg->short_name = short_name;
  arg->long_name = long_name;
  arg->description = description;
  arg->dest = dest;
  arg->type = type;
  arg->nargs = nargs;
  arg->validate = validate;
  arg->err_msg = err_msg;
  arg->count = 0;
  arg->is_flag = false;
  arg->has_value = false;

  arg->repeated_values = nullptr;
  arg->repeated_capacity = 0;
  arg->repeated_size = 0;

  parser->args_count++;
  return true;
}

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, int* dest, const char* description,
                 Nargs nargs, ValidateInt validate, const char* err_msg) {
  return AddArgumentCommon(parser, short_name, long_name, dest, description,
                           nargs, kArgInt, reinterpret_cast<void*>(validate),
                           err_msg);
}

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, float* dest, const char* description,
                 Nargs nargs, ValidateFloat validate, const char* err_msg) {
  return AddArgumentCommon(parser, short_name, long_name, dest, description,
                           nargs, kArgFloat, reinterpret_cast<void*>(validate),
                           err_msg);
}

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, char* dest, const char* description,
                 Nargs nargs, ValidateString validate, const char* err_msg) {
  return AddArgumentCommon(parser, short_name, long_name, dest, description,
                           nargs, kArgString, reinterpret_cast<void*>(validate),
                           err_msg);
}

bool AddArgument(ArgumentParser parser, const char* short_name,
                 const char* long_name, char (*dest)[128],
                 const char* description, Nargs nargs, ValidateString validate,
                 const char* err_msg) {
  return AddArgumentCommon(parser, short_name, long_name, dest, description,
                           nargs, kArgString, reinterpret_cast<void*>(validate),
                           err_msg);
}

// позиционные аргументы
bool AddArgument(ArgumentParser parser, int* dest, const char* description,
                 Nargs nargs, ValidateInt validate, const char* err_msg) {
  return AddArgumentCommon(parser, nullptr, nullptr, dest, description, nargs,
                           kArgInt, reinterpret_cast<void*>(validate), err_msg);
}

bool AddArgument(ArgumentParser parser, float* dest, const char* description,
                 Nargs nargs, ValidateFloat validate, const char* err_msg) {
  return AddArgumentCommon(parser, nullptr, nullptr, dest, description, nargs,
                           kArgFloat, reinterpret_cast<void*>(validate),
                           err_msg);
}

bool AddArgument(ArgumentParser parser, char (*dest)[128],
                 const char* description, Nargs nargs, ValidateString validate,
                 const char* err_msg) {
  return AddArgumentCommon(parser, nullptr, nullptr, dest, description, nargs,
                           kArgString, reinterpret_cast<void*>(validate),
                           err_msg);
}

bool AddArgument(ArgumentParser parser, char* dest, const char* description,
                 Nargs nargs, ValidateString validate, const char* err_msg) {
  return AddArgumentCommon(parser, nullptr, nullptr, dest, description, nargs,
                           kArgString, reinterpret_cast<void*>(validate),
                           err_msg);
}

void AddHelp(ArgumentParser parser) {
  if (!parser) return;
  AddFlag(parser, "-h", "--help", &parser->show_help, "help", false);
}

void PrintHelp(ArgumentParser parser) {
  if (!parser) {
    std::cout << "Argument Parser Library\n";
    std::cout << "=======================\n\n";
    std::cout << "This library provides command-line argument parsing "
                 "functionality.\n\n";

    std::cout << "Nargs options:\n";
    std::cout << "  kNargsRequired  - exactly one value (default)\n";
    std::cout << "  kNargsOptional  - zero or one value\n";
    std::cout << "  kNargsOneOrMore - one or more values\n";
    std::cout << "  kNargsZeroOrMore - zero or more values\n\n";

    std::cout << "Supported argument types:\n";
    std::cout << "  - Flags (boolean)\n";
    std::cout << "  - Integers\n";
    std::cout << "  - Floating-point numbers\n";
    std::cout << "  - Strings\n\n";

    std::cout << "Available functions:\n";
    std::cout << "  CreateParser()     - Create argument parser instance\n";
    std::cout << "  AddFlag()          - Add boolean flag argument\n";
    std::cout << "  AddIntArgument()   - Add integer argument\n";
    std::cout << "  AddFloatArgument() - Add floating-point argument\n";
    std::cout << "  AddStringArgument()- Add string argument\n";
    std::cout << "  Parse()            - Parse command line arguments\n";
    std::cout << "  GetRepeated()      - Get repeated argument values\n";
    std::cout << "  GetRepeatedCount() - Get number of repeated values\n";
    std::cout << "  AddHelp()          - Add automatic --help flag\n";
    std::cout << "  FreeParser()       - Clean up parser resources\n\n";
  } else {
    if (parser->program_name) {
      std::cout << "Usage: " << parser->program_name << std::endl;
    } else {
      std::cout << "Usage: " << "program" << std::endl;
    }
    std::cout << "Library for parsing command line arguments" << std::endl;
    bool has_positional = false;
    for (int i = 0; i < parser->args_count; ++i) {
      ArgumentSpec* arg = &parser->args[i];
      if (!arg->short_name && !arg->long_name && arg->description) {
        if (!has_positional) {
          std::cout << "Positional arguments:\n";
          has_positional = true;
        }
        std::cout << "  " << arg->description;

        switch (arg->nargs) {
          case kNargsOneOrMore:
            std::cout << " (one or more)";
            break;
          case kNargsZeroOrMore:
            std::cout << " (zero or more)";
            break;
          case kNargsRequired:
            std::cout << " (required)";
            break;
          case kNargsOptional:
            std::cout << " (optional)";
            break;
        }

        if (arg->err_msg) {
          std::cout << " - " << arg->err_msg;
        }
        std::cout << "\n";
      }
    }
    if (has_positional) {
      std::cout << "\n";
    }
    bool has_named = false;
    for (int i = 0; i < parser->args_count; ++i) {
      ArgumentSpec* arg = &parser->args[i];
      if ((arg->short_name || arg->long_name) && arg->description) {
        if (!has_named) {
          std::cout << "Options:\n";
          has_named = true;
        }

        std::cout << "  ";
        if (arg->short_name && arg->long_name) {
          std::cout << arg->short_name << ", " << arg->long_name;
        } else if (arg->short_name) {
          std::cout << arg->short_name;
        } else if (arg->long_name) {
          std::cout << arg->long_name;
        }

        if (!arg->is_flag) {
          std::cout << " <value>";

          switch (arg->nargs) {
            case kNargsOneOrMore:
              std::cout << " (one or more values)";
              break;
            case kNargsZeroOrMore:
              std::cout << " (zero or more values)";
              break;
          }
        }

        std::cout << " - " << arg->description;

        if (arg->err_msg) {
          std::cout << " - " << arg->err_msg;
        }
        std::cout << "\n";
      }
    }

    std::cout << "\nUse -h or --help to show this help message\n";
  }
}
}  // namespace nargparse