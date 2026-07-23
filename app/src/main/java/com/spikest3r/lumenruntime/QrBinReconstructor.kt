package com.spikest3r.lumenruntime

import android.util.Base64
import org.json.JSONObject
import java.util.zip.CRC32

class QrBinReconstructor {

    class ReconstructionException(message: String) : Exception(message)

    data class Chunk(
        val name: String,
        val total: Int,
        val sizeBytes: Int,
        val crcExpected: Long,
        val index: Int,
        val data: ByteArray
    )

    private val chunksByName: MutableMap<String, MutableMap<Int, Chunk>> = mutableMapOf()

    var activeName: String? = null
        private set

    fun addPayload(rawText: String): Boolean {
        val json = try {
            JSONObject(rawText)
        } catch (e: Exception) {
            return false
        }

        val name = json.optString("n", null) ?: return false
        val total = if (json.has("t")) json.optInt("t", -1) else return false
        val sizeBytes = if (json.has("sz")) json.optInt("sz", -1) else return false
        val crcExpected = if (json.has("crc")) json.optLong("crc", -1) else return false
        val index = if (json.has("i")) json.optInt("i", -1) else return false
        val dataB64 = json.optString("d", null) ?: return false

        if (total < 0 || sizeBytes < 0 || crcExpected < 0 || index < 0) return false

        val dataBytes = try {
            Base64.decode(dataB64, Base64.DEFAULT)
        } catch (e: IllegalArgumentException) {
            return false
        }

        if (activeName == null) activeName = name

        val chunk = Chunk(name, total, sizeBytes, crcExpected, index, dataBytes)
        val group = chunksByName.getOrPut(name) { mutableMapOf() }
        group[index] = chunk
        return true
    }

    fun namesSeen(): Set<String> = chunksByName.keys

    fun collectedCount(name: String? = activeName): Int =
        name?.let { chunksByName[it]?.size } ?: 0

    fun expectedTotal(name: String? = activeName): Int? =
        name?.let { chunksByName[it]?.values?.firstOrNull()?.total }

    fun missingIndices(name: String? = activeName): List<Int> {
        val n = name ?: return emptyList()
        val group = chunksByName[n] ?: return emptyList()
        val total = group.values.firstOrNull()?.total ?: return emptyList()
        return (0 until total).filter { it !in group }
    }

    fun isComplete(name: String? = activeName): Boolean {
        val n = name ?: return false
        val group = chunksByName[n] ?: return false
        val total = group.values.firstOrNull()?.total ?: return false
        if (group.size != total) return false
        return (0 until total).all { it in group }
    }

    fun reconstruct(name: String? = activeName): ByteArray {
        val n = name ?: throw ReconstructionException("No chunks scanned yet.")
        val group = chunksByName[n]
            ?: throw ReconstructionException("No chunks found for group '$n'.")

        if (chunksByName.size > 1) {
            throw ReconstructionException(
                "Multiple distinct file groups found in scanned input: ${chunksByName.keys}. " +
                        "Select one group via reconstruct(name)."
            )
        }

        val first = group.values.first()
        val total = first.total
        val sizeBytes = first.sizeBytes
        val crcExpected = first.crcExpected

        for (c in group.values) {
            if (c.total != total || c.crcExpected != crcExpected) {
                throw ReconstructionException(
                    "Inconsistent chunk set (mismatched total/crc); mixed files or corrupted scan."
                )
            }
        }

        val missing = (0 until total).filter { it !in group }
        if (missing.isNotEmpty()) {
            throw ReconstructionException("Missing ${missing.size} of $total chunks: $missing")
        }

        val output = java.io.ByteArrayOutputStream(sizeBytes.coerceAtLeast(0))
        for (i in 0 until total) {
            output.write(group.getValue(i).data)
        }
        val data = output.toByteArray()

        if (data.size != sizeBytes) {
            throw ReconstructionException(
                "Reconstructed size ${data.size} != expected $sizeBytes"
            )
        }

        val crc32 = CRC32()
        crc32.update(data)
        val crcActual = crc32.value
        if (crcActual != crcExpected) {
            throw ReconstructionException(
                "CRC mismatch! expected %08x, got %08x. File is corrupted."
                    .format(crcExpected, crcActual)
            )
        }

        return data
    }

    fun reset() {
        chunksByName.clear()
        activeName = null
    }
}