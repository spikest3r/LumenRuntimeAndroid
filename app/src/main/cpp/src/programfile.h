#pragma once
#include "includes.h"
#include "types.h"

class BinaryProgram {
public:
    std::vector<uint8_t> bytecode;
    std::vector<std::string> stringPool;
    std::vector<double> constPool;
    int variableCount = 0;
    std::string debugData;

    bool save(const std::string& path);
    bool load(const std::string& path);

    bool save(std::ostream& out);
    bool load(std::istream& in);
};

void constructProgData(VMProgramData* progData, BinaryProgram* inProg);