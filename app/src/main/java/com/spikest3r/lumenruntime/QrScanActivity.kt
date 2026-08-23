package com.spikest3r.lumenruntime

import android.content.ContentValues
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Bundle
import android.provider.MediaStore
import android.widget.Button
import android.widget.TextView
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.core.content.FileProvider
import com.google.mlkit.vision.barcode.BarcodeScanning
import com.google.mlkit.vision.barcode.common.Barcode
import com.google.mlkit.vision.common.InputImage
import java.io.File


class QrScanActivity : AppCompatActivity() {

    private val reconstructor = QrBinReconstructor()
    private val barcodeScanner = BarcodeScanning.getClient()

    private lateinit var statusText: TextView
    private lateinit var scanNextButton: Button
    private lateinit var finishButton: Button

    private lateinit var pendingPhotoUri: Uri
    private lateinit var pendingPhotoFile: File

    // Launcher for the camera capture intent.
    private val takePictureLauncher = registerForActivityResult(
        ActivityResultContracts.TakePicture()
    ) { success ->
        val uri = pendingPhotoUri
        if (success && uri != null) {
            decodeQrFromUri(uri)
        } else {
            Toast.makeText(this, "Capture cancelled or failed", Toast.LENGTH_SHORT).show()
        }
    }

    // Launcher for the CAMERA runtime permission.
    private val requestCameraPermission = registerForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (granted) {
            launchCamera()
        } else {
            Toast.makeText(this, "Camera permission is required to scan codes", Toast.LENGTH_LONG).show()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_qr_scan)

        // Clean up stale QR scan files from previous incomplete sessions
        val qrScanDir = File(cacheDir, "qr_scans")
        if (qrScanDir.exists() && qrScanDir.isDirectory) {
            qrScanDir.listFiles()?.forEach { file ->
                try {
                    file.delete()
                } catch (e: Exception) {
                    // Ignore cleanup errors
                }
            }
        }

        statusText = findViewById(R.id.statusText)
        scanNextButton = findViewById(R.id.scanNextButton)
        finishButton = findViewById(R.id.finishButton)

        scanNextButton.setOnClickListener { requestCameraAndCapture() }
        finishButton.setOnClickListener { finishReconstruction() }

        updateStatus()
    }

    private val scanChooserLauncher = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        if (result.resultCode != RESULT_OK) return@registerForActivityResult

        val galleryUri = result.data?.data
        if (galleryUri != null) {
            decodeQrFromUri(galleryUri)
        } else {
            decodeQrFromUri(pendingPhotoUri)
        }
    }

    private fun requestCameraAndCapture() {
        when {
            ContextCompat.checkSelfPermission(this, android.Manifest.permission.CAMERA) ==
                    PackageManager.PERMISSION_GRANTED -> launchScanChooser()
            else -> requestCameraPermission.launch(android.Manifest.permission.CAMERA)
        }
    }

    private fun launchScanChooser() {
        val qrScanDir = File(cacheDir, "qr_scans").apply { mkdirs() }
        val photoFile = File(qrScanDir, "qr_scan_${System.currentTimeMillis()}.jpg")
        val photoUri = FileProvider.getUriForFile(this, "${packageName}.fileprovider", photoFile)

        pendingPhotoUri = photoUri
        pendingPhotoFile = photoFile

        val cameraIntent = Intent(MediaStore.ACTION_IMAGE_CAPTURE).apply {
            putExtra(MediaStore.EXTRA_OUTPUT, photoUri)
            addFlags(Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
        }

        val galleryIntent = Intent(Intent.ACTION_GET_CONTENT).apply {
            type = "image/*"
        }

        val chooser = Intent.createChooser(galleryIntent, "Import QR").apply {
            putExtra(Intent.EXTRA_INITIAL_INTENTS, arrayOf(cameraIntent))
        }

        scanChooserLauncher.launch(chooser)
    }

    private fun launchCamera() {
        val qrScanDir = File(cacheDir, "qr_scans").apply { mkdirs() }
        val photoFile = File(qrScanDir, "qr_scan_${System.currentTimeMillis()}.jpg")

        val uri = FileProvider.getUriForFile(
            this,
            "${packageName}.fileprovider",
            photoFile
        )

        pendingPhotoUri = uri
        pendingPhotoFile = photoFile   // keep this around so you can delete/read it later
        takePictureLauncher.launch(uri)
    }

    private fun decodeQrFromUri(uri: Uri) {
        val bitmap = try {
            contentResolver.openInputStream(uri)?.use { stream ->
                BitmapFactory.decodeStream(stream)
            }
        } catch (e: Exception) {
            null
        }

        if (bitmap == null) {
            Toast.makeText(this, "Could not read captured image", Toast.LENGTH_SHORT).show()
            // Delete the photo file if it was from our managed camera/gallery
            if (uri == pendingPhotoUri) {
                try {
                    pendingPhotoFile.delete()
                } catch (e: Exception) {
                    // Ignore cleanup errors
                }
            }
            return
        }

        val image = InputImage.fromBitmap(bitmap, 0)
        barcodeScanner.process(image)
            .addOnSuccessListener { barcodes: List<Barcode> ->
                try {
                    if (barcodes.isEmpty()) {
                        Toast.makeText(this, "No QR code found in that photo, try again", Toast.LENGTH_SHORT).show()
                        return@addOnSuccessListener
                    }
                    var anyAccepted = false
                    for (barcode in barcodes) {
                        val raw = barcode.rawValue ?: continue
                        if (reconstructor.addPayload(raw)) anyAccepted = true
                    }
                    if (!anyAccepted) {
                        Toast.makeText(this, "QR found but payload wasn't a recognized chunk", Toast.LENGTH_SHORT).show()
                    }
                    updateStatus()
                } finally {
                    // Clean up resources: Bitmap and photo file
                    // Must recycle after ML Kit callbacks complete (not before)
                    bitmap.recycle()
                    if (uri == pendingPhotoUri) {
                        try {
                            pendingPhotoFile.delete()
                        } catch (e: Exception) {
                            // Ignore cleanup errors
                        }
                    }
                }
            }
            .addOnFailureListener {
                try {
                    Toast.makeText(this, "QR decode failed: ${it.message}", Toast.LENGTH_SHORT).show()
                } finally {
                    // Clean up resources even on failure
                    bitmap.recycle()
                    if (uri == pendingPhotoUri) {
                        try {
                            pendingPhotoFile.delete()
                        } catch (e: Exception) {
                            // Ignore cleanup errors
                        }
                    }
                }
            }
    }

    private fun updateStatus() {
        val collected = reconstructor.collectedCount()
        val total = reconstructor.expectedTotal()
        val missing = reconstructor.missingIndices()

        statusText.text = when {
            total == null -> "No chunks scanned yet. Tap 'Scan next code' to begin."
            reconstructor.isComplete() -> "All $total chunks collected. Ready to finish."
            else -> "Collected $collected / $total chunks. Missing: ${missing.joinToString()}"
        }

        finishButton.isEnabled = reconstructor.isComplete()
    }

    private fun finishReconstruction() {
        try {
            val bytes: ByteArray = reconstructor.reconstruct()
            onBinReady(bytes)
        } catch (e: QrBinReconstructor.ReconstructionException) {
            Toast.makeText(this, "Reconstruction failed: ${e.message}", Toast.LENGTH_LONG).show()
        }
    }

    private fun onBinReady(bytes: ByteArray) {
        // Example: expose as a stream for downstream processing.
        val inputStream = java.io.ByteArrayInputStream(bytes)

        Toast.makeText(this, "Reconstructed ${bytes.size} bytes successfully", Toast.LENGTH_LONG).show()

        val result = LumenBridge.importBytecode(bytes)

        val resultIntent = Intent()

        if(result) setResult(RESULT_OK, resultIntent)
        else setResult(RESULT_CANCELED, resultIntent)

        // cleanup
        inputStream.close()
        pendingPhotoFile?.delete()

        finish()
    }

    override fun onDestroy() {
        super.onDestroy()
        barcodeScanner.close()
    }
}