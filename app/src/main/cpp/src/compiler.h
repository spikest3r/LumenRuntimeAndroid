#pragma once
#include "includes.h"
#include "helpers.h"
#include "types.h"
#include "tokenizer.h"

int compile(std::string fileName,
    CompilerData* compilerData,
    std::string& debugData,
    bool verbose = false, bool debugInfo = false
);

int compileFromFile(std::ifstream& file,
    CompilerData* compilerData,
    std::string& debugData,
    bool verbose = false, bool debugInfo = false, std::string fileName = ""
);

int compileFromText(const std::string& text,
    CompilerData* compilerData,
    std::string& debugData,
    bool verbose = false, bool debugInfo = false, std::string fileName = ""
);

int compileFromScript(const std::string& script,
    CompilerData* compilerData,
    std::string& debugData
);

void compileExpression(
    std::string expr, CompilerData* data, std::vector<uint8_t>& bytecode
);
