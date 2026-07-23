package com.spikest3r.lumenruntime

object LumenBridge {

    init {
        System.loadLibrary("lumen_native")
    }

    external fun importBytecode(bytecode: ByteArray): Boolean
    external fun compileSource(source: String): String
    external fun runProgram(): String
    external fun isCompiled(): Boolean
    external fun disassemble(): String
    external fun nativeRequestStop()
    external fun setCompileFlagFalse()
}