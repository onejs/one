package dev.peach.core

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.HardwareBuffer
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.ImageFormat
import android.graphics.Matrix
import android.graphics.Rect
import android.media.Image
import android.media.ImageReader
import android.media.MediaMetadataRetriever
import android.util.Base64
import android.util.Size
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.view.OrientationEventListener
import android.view.Surface
import androidx.camera.core.Camera
import androidx.camera.core.CameraSelector
import androidx.camera.core.DynamicRange
import androidx.camera.core.ExperimentalGetImage
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.ImageCapture
import androidx.camera.core.ImageCaptureException
import androidx.camera.core.ImageProxy
import androidx.camera.core.FlashState
import androidx.camera.core.ImmutableImageInfo
import androidx.camera.core.Preview
import androidx.camera.core.UseCase
import androidx.camera.core.impl.ImageReaderProxy
import androidx.camera.core.impl.TagBundle
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.camera.video.FileOutputOptions
import androidx.camera.video.Recorder
import androidx.camera.video.Recording
import androidx.camera.video.VideoCapture
import androidx.camera.video.VideoRecordEvent
import androidx.core.content.ContextCompat
import androidx.fragment.app.FragmentActivity
import com.google.mlkit.vision.barcode.BarcodeScannerOptions
import com.google.mlkit.vision.barcode.BarcodeScanning
import com.google.mlkit.vision.barcode.common.Barcode
import com.google.mlkit.vision.common.InputImage
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.util.UUID
import java.util.concurrent.Executor
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import java.time.Duration
import java.util.function.BiConsumer
import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.max

private class CameraFrameReader(private val reader: ImageReader) : ImageReaderProxy {
    override fun acquireLatestImage(): ImageProxy? = reader.acquireLatestImage()?.let(::Input)
    override fun acquireNextImage(): ImageProxy? = reader.acquireNextImage()?.let(::Input)
    override fun close() = reader.close()
    override fun getHeight() = reader.height
    override fun getWidth() = reader.width
    override fun getImageFormat() = reader.imageFormat
    override fun getMaxImages() = reader.maxImages
    override fun getSurface() = reader.surface
    override fun clearOnImageAvailableListener() = reader.setOnImageAvailableListener(null, null)

    override fun setOnImageAvailableListener(
        listener: ImageReaderProxy.OnImageAvailableListener, executor: Executor,
    ) = reader.setOnImageAvailableListener(
        { executor.execute { listener.onImageAvailable(this) } }, Handler(Looper.getMainLooper()),
    )

    private class Input(private val frame: Image) : ImageProxy {
        private val info = ImmutableImageInfo.create(
            TagBundle.emptyBundle(), frame.timestamp, 0, Matrix(), FlashState.UNKNOWN,
        )
        override fun getImageInfo() = info
        @ExperimentalGetImage override fun getImage() = frame
        override fun getCropRect() = frame.cropRect
        override fun setCropRect(rect: Rect?) { frame.cropRect = rect }
        override fun getWidth() = frame.width
        override fun getHeight() = frame.height
        override fun getFormat() = frame.format
        override fun close() = frame.close()
        override fun getPlanes(): Array<ImageProxy.PlaneProxy> = frame.planes.map { Plane(it) }.toTypedArray()

        private class Plane(private val plane: Image.Plane) : ImageProxy.PlaneProxy {
            override fun getRowStride() = plane.rowStride
            override fun getPixelStride() = plane.pixelStride
            override fun getBuffer() = plane.buffer
        }
    }
}

class PeachCameraView(
    private val activity: FragmentActivity,
    context: Context,
    private val node: Long,
    private val events: BiConsumer<String, String>,
) : android.widget.FrameLayout(context) {
    private val previewView = PreviewView(context).apply {
        implementationMode = PreviewView.ImplementationMode.COMPATIBLE
        scaleType = PreviewView.ScaleType.FILL_CENTER
        layoutParams = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT)
    }

    fun showPreview(shown: Boolean) { previewView.alpha = if (shown) 1f else 0f }

    private var active = false
    private var facing = "back"
    private var codeTypes: List<String> = emptyList()
    private var flash = "off"
    private var torch = false
    private var zoom = 0.0
    private var fps = Double.NaN
    private var hdr = false
    private var stabilization = "off"
    private var generation = 0
    private var lastState = ""
    private var provider: ProcessCameraProvider? = null
    private var camera: Camera? = null
    private var imageCapture: ImageCapture? = null
    private var frameTap: FrameTap? = null
    private var useCases: List<UseCase> = emptyList()
    private var movie: Movie? = null
    private var captureRotation = Surface.ROTATION_0
    @Volatile private var frameChannel = 0L
    private val convertingFrame = AtomicBoolean(false)

    // captures follow the device's physical orientation, as CameraX documents
    // for activities that handle configuration changes or lock orientation.
    private val orientationListener = object : OrientationEventListener(activity) {
        override fun onOrientationChanged(orientation: Int) {
            if (orientation == ORIENTATION_UNKNOWN) return
            captureRotation = when (orientation) {
                in 45 until 135 -> Surface.ROTATION_270
                in 135 until 225 -> Surface.ROTATION_180
                in 225 until 315 -> Surface.ROTATION_90
                else -> Surface.ROTATION_0
            }
            imageCapture?.targetRotation = captureRotation
            movie?.capture?.targetRotation = captureRotation
        }
    }

    init {
        addView(previewView)
        contentDescription = "Camera preview"
    }

    private fun configure(
        active: Boolean, facing: String, codeTypes: List<String>, fps: Double, hdr: Boolean,
        stabilization: String,
    ) {
        if (this.active == active && this.facing == facing && this.codeTypes == codeTypes &&
            this.fps.compareTo(fps) == 0 && this.hdr == hdr && this.stabilization == stabilization) return
        this.active = active
        this.facing = facing
        this.codeTypes = codeTypes
        this.fps = fps
        this.hdr = hdr
        this.stabilization = stabilization
        refresh()
    }

    // flash, torch and zoom change the bound camera without rebinding.
    private fun configureCapture(flash: String, torch: Boolean, zoom: Double) {
        this.flash = flash
        this.torch = torch
        this.zoom = zoom
        applyCaptureSettings()
    }

    private fun applyCaptureSettings() {
        imageCapture?.flashMode = when (flash) {
            "on" -> ImageCapture.FLASH_MODE_ON
            "auto" -> ImageCapture.FLASH_MODE_AUTO
            else -> ImageCapture.FLASH_MODE_OFF
        }
        val bound = camera ?: return
        if (bound.cameraInfo.hasFlashUnit()) bound.cameraControl.enableTorch(torch)
        bound.cameraControl.setLinearZoom(zoom.toFloat())
    }

    fun applyZoom(zoom: Double) {
        if (this.zoom == zoom) return
        this.zoom = zoom
        camera?.cameraControl?.setLinearZoom(zoom.toFloat())
    }

    private var hadActive = false
    private var disposed = false

    fun configure(
        active: Boolean?,
        facing: String,
        codeTypes: List<String>,
        flash: String,
        torch: Boolean,
        zoom: Double,
        fps: Double,
        hdr: Boolean,
        stabilization: String,
        frameChannel: Long,
    ) {
        val nextActive = active ?: if (hadActive) true else this.active
        updateFrameChannel(frameChannel)
        configureCapture(flash, torch, zoom)
        configure(nextActive, facing, codeTypes, fps, hdr, stabilization)
        hadActive = active != null
        if (lastState.isNotEmpty()) dispatchState(lastState)
    }

    fun dispose() {
        disposed = true
        updateFrameChannel(0L)
        active = false
        facing = "back"
        codeTypes = emptyList()
        flash = "off"
        torch = false
        zoom = 0.0
        refresh()
        orientationListener.disable()
    }

    private fun updateFrameChannel(channel: Long) {
        val previous = frameChannel
        frameChannel = channel
        if (previous != 0L && previous != channel) closeProcessorChannel(previous)
    }

    fun takePicture(requestId: Int, quality: Double, base64: Boolean) {
        val capture = imageCapture
        if (capture == null || lastState != "ready" && lastState != "unsupported") {
            val state = lastState.ifEmpty { "waiting" }
            emitPictureError(requestId, "E_CAMERA_NOT_READY", "CameraView is not ready to take a picture (state: $state)")
            return
        }
        val current = generation
        capture.takePicture(
            sharedCaptureExecutor,
            object : ImageCapture.OnImageCapturedCallback() {
                override fun onCaptureSuccess(image: ImageProxy) {
                    val result = try {
                        savePicture(image, quality, base64)
                    } catch (e: Exception) {
                        null
                    } finally {
                        image.close()
                    }
                    post {
                        when {
                            generation != current ->
                                emitPictureError(requestId, "E_CAMERA_INACTIVE", "CameraView stopped before the picture was taken")
                            result == null ->
                                emitPictureError(requestId, "E_CAMERA_CAPTURE", "The camera returned no image data")
                            else -> dispatchPicture(requestId, result, "")
                        }
                    }
                }

                override fun onError(exception: ImageCaptureException) {
                    post {
                        if (generation != current) {
                            emitPictureError(requestId, "E_CAMERA_INACTIVE", "CameraView stopped before the picture was taken")
                        } else {
                            emitPictureError(requestId, "E_CAMERA_CAPTURE", exception.message ?: "The capture failed")
                        }
                    }
                }
            },
        )
    }

    private class SavedPicture(val uri: String, val width: Int, val height: Int, val base64: String)

    private class Movie(
        val startId: Int,
        val file: File,
        val capture: VideoCapture<Recorder>,
        val photo: ImageCapture,
        val previewStreams: List<UseCase>,
    ) {
        var recording: Recording? = null
        var stopId: Int? = null
        var started = false
        var result: JSONObject? = null
    }

    @android.annotation.SuppressLint("MissingPermission")
    fun startRecording(requestId: Int, audio: Boolean) {
        val provider = provider
        val photo = imageCapture
        if (provider == null || camera == null || photo == null || movie != null) {
            emitRecording(requestId, error = "E_CAMERA_RECORD: Camera is unavailable or already recording")
            return
        }
        if (audio && ContextCompat.checkSelfPermission(activity, Manifest.permission.RECORD_AUDIO) !=
            PackageManager.PERMISSION_GRANTED) {
            emitRecording(requestId, error = "E_CAMERA_AUDIO_PERMISSION: Microphone access is required")
            return
        }
        val recorder = Recorder.Builder().build()
        val capture = VideoCapture.withOutput(recorder)
        capture.targetRotation = captureRotation
        val entry = Movie(requestId, File(cameraDirectory(), "${UUID.randomUUID()}.mp4"), capture, photo, useCases)
        try {
            bindStreams(provider, useCases.filter { it !== photo } + capture, null)
            movie = entry
            val pending = recorder.prepareRecording(activity, FileOutputOptions.Builder(entry.file).build())
            if (audio) pending.withAudioEnabled()
            entry.recording = pending.start(sharedCaptureExecutor) { event ->
                when (event) {
                    is VideoRecordEvent.Start -> post {
                        if (movie === entry) {
                            entry.started = true
                            emitRecording(requestId)
                        }
                    }
                    is VideoRecordEvent.Finalize -> {
                        val result = readRecording(entry.file, event)
                        post { finishRecording(entry, result) }
                    }
                    else -> Unit
                }
            }
        } catch (e: Exception) {
            movie = null
            restorePreview(entry)
            entry.file.delete()
            emitRecording(requestId, error = "E_CAMERA_RECORD: ${e.message ?: "Video capture failed"}")
        }
    }

    fun stopRecording(requestId: Int) {
        val entry = movie
        if (entry == null || entry.stopId != null) {
            emitRecording(requestId, error = "E_CAMERA_RECORD: Camera is not recording")
            return
        }
        entry.stopId = requestId
        val ready = entry.result
        if (ready != null) finishRecording(entry, ready)
        else entry.recording?.stop()
    }

    private fun finishRecording(entry: Movie, result: JSONObject) {
        if (movie !== entry) {
            entry.file.delete()
            return
        }
        if (entry.recording != null) restorePreview(entry)
        entry.recording = null
        val id = entry.stopId
        if (!entry.started) emitRecording(entry.startId, result)
        if (id != null) emitRecording(id, result)
        if (id != null || !entry.started) movie = null
        else entry.result = result
    }

    private fun restorePreview(entry: Movie) {
        val provider = provider ?: return
        try {
            bindStreams(provider, entry.previewStreams, entry.photo)
        } catch (e: Exception) {
            emitState("failed")
        }
    }

    private fun emitRecording(id: Int, result: JSONObject = JSONObject(), error: String = "") {
        if (disposed) return
        events.accept("onNativeCameraRecording", result.put("requestId", id)
            .put("error", result.optString("error", error)).toString())
    }

    private fun readRecording(file: File, event: VideoRecordEvent.Finalize): JSONObject {
        try {
            if (event.hasError()) throw IllegalStateException(event.cause?.message ?: "Video capture failed")
            MediaMetadataRetriever().use { reader ->
                reader.setDataSource(file.absolutePath)
                val width = reader.extractMetadata(MediaMetadataRetriever.METADATA_KEY_VIDEO_WIDTH)?.toIntOrNull()
                val height = reader.extractMetadata(MediaMetadataRetriever.METADATA_KEY_VIDEO_HEIGHT)?.toIntOrNull()
                val rotation = reader.extractMetadata(MediaMetadataRetriever.METADATA_KEY_VIDEO_ROTATION)?.toIntOrNull() ?: 0
                if (width == null || height == null) throw IllegalStateException("The camera returned no video")
                return JSONObject().put("uri", android.net.Uri.fromFile(file).toString())
                    .put("width", if (rotation % 180 == 0) width else height)
                    .put("height", if (rotation % 180 == 0) height else width)
                    .put("duration", event.recordingStats.recordedDurationNanos / 1_000_000_000.0)
            }
        } catch (e: Exception) {
            file.delete()
            return JSONObject().put("error", "E_CAMERA_RECORD: ${e.message ?: "Video capture failed"}")
        }
    }

    private fun cameraDirectory() = File(activity.cacheDir, "Camera").apply { mkdirs() }

    // decodes the captured jpeg, turns it upright and re-encodes it at the
    // requested quality into cache/Camera, as Expo's camera does.
    private fun savePicture(image: ImageProxy, quality: Double, base64: Boolean): SavedPicture? {
        val buffer = image.planes.firstOrNull()?.buffer ?: return null
        val bytes = ByteArray(buffer.remaining())
        buffer.get(bytes)
        val decoded = BitmapFactory.decodeByteArray(bytes, 0, bytes.size) ?: return null
        val rotation = image.imageInfo.rotationDegrees
        val upright = if (rotation == 0) {
            decoded
        } else {
            Bitmap.createBitmap(
                decoded, 0, 0, decoded.width, decoded.height,
                Matrix().apply { postRotate(rotation.toFloat()) }, true,
            )
        }
        val encoded = ByteArrayOutputStream().use { stream ->
            upright.compress(Bitmap.CompressFormat.JPEG, (quality * 100).toInt(), stream)
            stream.toByteArray()
        }
        val directory = cameraDirectory()
        val file = File(directory, "${UUID.randomUUID()}.jpg")
        file.writeBytes(encoded)
        return SavedPicture(
            uri = android.net.Uri.fromFile(file).toString(),
            width = upright.width,
            height = upright.height,
            base64 = if (base64) Base64.encodeToString(encoded, Base64.NO_WRAP) else "",
        )
    }

    private fun emitPictureError(requestId: Int, code: String, message: String) {
        dispatchPicture(requestId, null, "$code: $message")
    }

    private fun dispatchPicture(requestId: Int, picture: SavedPicture?, error: String) {
        if (disposed) return
        events.accept("onNativeCameraPicture", JSONObject()
            .put("requestId", requestId)
            .put("uri", picture?.uri ?: "")
            .put("width", picture?.width ?: 0)
            .put("height", picture?.height ?: 0)
            .put("base64", picture?.base64 ?: "")
            .put("error", error).toString())
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        if (Build.VERSION.SDK_INT >= 29) setFrameSource(node, true)
        orientationListener.enable()
        refresh()
    }

    override fun onDetachedFromWindow() {
        generation += 1
        releaseSession()
        if (Build.VERSION.SDK_INT >= 29) setFrameSource(node, false)
        orientationListener.disable()
        super.onDetachedFromWindow()
    }

    private fun emitState(state: String) {
        if (lastState == state) return
        lastState = state
        dispatchState(state)
    }

    private fun dispatchState(state: String) {
        if (!disposed) events.accept("onNativeCameraState", JSONObject().put("state", state).toString())
    }

    private fun emitCode(type: String, data: String, rect: Rect?, size: Size, mirrored: Boolean) {
        if (disposed) return
        val event = JSONObject().put("type", type).put("data", data)
        if (rect != null) {
            val scale = max(width.toDouble() / size.width, height.toDouble() / size.height)
            val density = resources.displayMetrics.density
            val x = if (mirrored) size.width - rect.right else rect.left
            event.put("bounds", JSONObject()
                .put("x", ((width - size.width * scale) / 2 + x * scale) / density)
                .put("y", ((height - size.height * scale) / 2 + rect.top * scale) / density)
                .put("width", rect.width() * scale / density)
                .put("height", rect.height() * scale / density))
        }
        events.accept("onNativeCameraCode", event.toString())
    }

    private fun releaseSession() {
        movie?.let { entry ->
            movie = null
            if (entry.recording != null) entry.recording?.stop()
            else entry.file.delete()
            if (!entry.started) emitRecording(entry.startId, error = "E_CAMERA_INACTIVE: Camera stopped")
            entry.stopId?.let { emitRecording(it, error = "E_CAMERA_INACTIVE: Camera stopped") }
        }
        frameTap?.stop()
        frameTap = null
        clearFrame(node, generation)
        try {
            provider?.unbind(*useCases.toTypedArray())
        } catch (e: Exception) {
            // unbinding a torn-down provider is a no-op for state purposes.
        }
        provider = null
        useCases = emptyList()
        camera = null
        imageCapture = null
    }

    private fun refresh() {
        if (!active || windowToken == null) {
            generation += 1
            releaseSession()
            // stay silent until the first determined state so a mount with
            // active=false keeps the JS 'waiting' state like the iOS view.
            if (lastState.isNotEmpty()) emitState("inactive")
            return
        }
        if (ContextCompat.checkSelfPermission(activity, Manifest.permission.CAMERA) !=
            PackageManager.PERMISSION_GRANTED
        ) {
            generation += 1
            releaseSession()
            emitState("permission-required")
            return
        }
        generation += 1
        val current = generation
        releaseSession()
        val selector = cameraSelector()
        val formats = codeTypes.mapNotNull { FORMAT_BY_NAME[it] }.toSet()
        val unsupported = codeTypes.isNotEmpty() && formats.isEmpty()
        val future = try {
            ProcessCameraProvider.getInstance(activity)
        } catch (e: Exception) {
            post { if (generation == current) emitState("failed") }
            return
        }
        future.addListener(
            {
                if (generation != current) return@addListener
                val cameraProvider = try {
                    future.get()
                } catch (e: Exception) {
                    emitState("failed")
                    return@addListener
                }
                if (!cameraProvider.hasCamera(selector)) {
                    emitState("unavailable")
                    return@addListener
                }
                try {
                    val info = cameraProvider.getCameraInfo(selector)
                    val previewBuilder = Preview.Builder()
                    if (fps.isFinite() && fps > 0) {
                        info.supportedFrameRateRanges.minWithOrNull(compareBy(
                            { max(it.lower - fps, max(fps - it.upper, 0.0)) },
                            { abs(it.upper - fps) },
                            { it.upper - it.lower },
                        ))?.let(previewBuilder::setTargetFrameRate)
                    }
                    if (hdr && info.querySupportedDynamicRanges(setOf(DynamicRange.HLG_10_BIT)).isNotEmpty())
                        previewBuilder.setDynamicRange(DynamicRange.HLG_10_BIT)
                    if (stabilization != "off" && Preview.getPreviewCapabilities(info).isStabilizationSupported)
                        previewBuilder.setPreviewStabilizationEnabled(true)
                    val preview = previewBuilder.build()
                    preview.setSurfaceProvider(previewView.surfaceProvider)
                    val capture = ImageCapture.Builder()
                        .setCaptureMode(ImageCapture.CAPTURE_MODE_MINIMIZE_LATENCY)
                        .setTargetRotation(captureRotation)
                        .build()
                    val scanner = if (formats.isNotEmpty()) {
                        val options = BarcodeScannerOptions.Builder()
                            .setBarcodeFormats(formats.first(), *formats.drop(1).toIntArray())
                            .build()
                        BarcodeScanning.getClient(options)
                    } else null
                    val tap = FrameTap(scanner, current, facing == "front")
                    frameTap = tap
                    val analysisBuilder = ImageAnalysis.Builder()
                        .setTargetResolution(Size(1280, 720))
                        .setBackpressureStrategy(ImageAnalysis.STRATEGY_BLOCK_PRODUCER)
                        .setImageQueueDepth(6)
                    if (Build.VERSION.SDK_INT >= 29) {
                        analysisBuilder.setImageReaderProxyProvider { width, height, format, depth, usage ->
                            CameraFrameReader(ImageReader.newInstance(width, height, format, depth,
                                usage or HardwareBuffer.USAGE_GPU_SAMPLED_IMAGE or HardwareBuffer.USAGE_CPU_READ_OFTEN))
                        }
                    }
                    val analysis = analysisBuilder.build()
                    analysis.setAnalyzer(sharedAnalyzerExecutor, tap)
                    bindStreams(cameraProvider, listOf(preview, capture, analysis), capture)
                    provider = cameraProvider
                    emitState(if (unsupported) "unsupported" else "ready")
                } catch (e: Exception) {
                    frameTap?.stop()
                    frameTap = null
                    emitState("failed")
                }
            },
            ContextCompat.getMainExecutor(activity)
        )
    }

    private fun cameraSelector() =
        if (facing == "front") CameraSelector.DEFAULT_FRONT_CAMERA else CameraSelector.DEFAULT_BACK_CAMERA

    private fun bindStreams(provider: ProcessCameraProvider, streams: List<UseCase>, photo: ImageCapture?) {
        if (useCases.isNotEmpty()) {
            provider.unbind(*useCases.toTypedArray())
            clearFrame(node, generation)
        }
        useCases = emptyList()
        camera = null
        imageCapture = null
        camera = provider.bindToLifecycle(activity, cameraSelector(), *streams.toTypedArray())
        useCases = streams
        imageCapture = photo
        applyCaptureSettings()
    }

    private class FrameLease(private val image: ImageProxy) {
        private val references = AtomicInteger(1)
        fun retain() { references.incrementAndGet() }
        fun release() { if (references.decrementAndGet() == 0) image.close() }
    }

    private inner class FrameTap(
        private val scanner: com.google.mlkit.vision.barcode.BarcodeScanner?,
        private val current: Int,
        private val mirrored: Boolean,
    ) : ImageAnalysis.Analyzer {
        private val running = AtomicBoolean(true)
        private val analyzing = AtomicBoolean(false)
        private var lastCodes: Set<String> = emptySet()

        fun stop() {
            running.set(false)
            scanner?.close()
        }

        @ExperimentalGetImage
        override fun analyze(proxy: ImageProxy) {
            val lease = FrameLease(proxy)
            try {
                val mediaImage = proxy.image ?: return
                if (!running.get()) return
                offerProcessorFrame(mediaImage, lease)
                val rotation = proxy.imageInfo.rotationDegrees
                if (wantsFrame(node)) {
                    val ready = Build.VERSION.SDK_INT < 33 ||
                        mediaImage.fence.use { !it.isValid || it.await(Duration.ZERO) }
                    if (ready) mediaImage.hardwareBuffer?.use { buffer ->
                        lease.retain()
                        if (!publishFrame(node, current, buffer, rotation, mirrored, Runnable { lease.release() }))
                            lease.release()
                    }
                }
                if (scanner == null || !analyzing.compareAndSet(false, true)) return
                val image = InputImage.fromMediaImage(mediaImage, rotation)
                val size = if (rotation % 180 == 0) Size(proxy.width, proxy.height) else Size(proxy.height, proxy.width)
                val scan = try {
                    scanner.process(image)
                } catch (e: IllegalStateException) {
                    analyzing.set(false)
                    return
                }
                lease.retain()
                scan
                    .addOnSuccessListener { barcodes ->
                        if (generation != current) return@addOnSuccessListener
                        val found = mutableSetOf<String>()
                        for (barcode in barcodes) {
                            val raw = barcode.rawValue ?: continue
                            val name = NAME_BY_FORMAT[barcode.format] ?: continue
                            val key = "$name:$raw"
                            if (found.add(key) && key !in lastCodes)
                                emitCode(name, raw, barcode.boundingBox, size, mirrored)
                        }
                        if (found.isNotEmpty()) lastCodes = found
                    }
                    .addOnCompleteListener {
                        lease.release()
                        analyzing.set(false)
                    }
            } finally {
                lease.release()
            }
        }
    }

    private fun offerProcessorFrame(image: Image, lease: FrameLease) {
        val channel = frameChannel
        if (channel == 0L || image.format != ImageFormat.YUV_420_888 ||
            !convertingFrame.compareAndSet(false, true)) return
        val frame = beginProcessorFrame(channel, image.width, image.height)
        if (frame == 0L) {
            convertingFrame.set(false)
            return
        }
        val timestamp = image.timestamp
        lease.retain()
        sharedProcessorExecutor.execute {
            var converted = false
            try {
                val (y, u, v) = image.planes
                val dataSpace = if (Build.VERSION.SDK_INT >= 33) image.dataSpace else 0
                converted = convertProcessorFrame(frame, y.buffer, u.buffer, v.buffer,
                    y.rowStride, u.rowStride, u.pixelStride, dataSpace)
            } catch (_: IllegalStateException) {
                // the camera can close its reader while a frame is in flight
            } finally {
                lease.release()
                finishProcessorFrame(frame, timestamp, converted)
                convertingFrame.set(false)
            }
        }
    }

    private external fun beginProcessorFrame(channel: Long, width: Int, height: Int): Long
    private external fun convertProcessorFrame(
        frame: Long, y: ByteBuffer, u: ByteBuffer, v: ByteBuffer,
        yStride: Int, chromaStride: Int, chromaStep: Int, dataSpace: Int,
    ): Boolean
    private external fun finishProcessorFrame(frame: Long, timestamp: Long, converted: Boolean)
    private external fun closeProcessorChannel(channel: Long)

    private external fun setFrameSource(node: Long, mounted: Boolean)
    private external fun clearFrame(node: Long, generation: Int)
    private external fun wantsFrame(node: Long): Boolean
    private external fun publishFrame(
        node: Long, generation: Int, frame: HardwareBuffer, rotation: Int, mirrored: Boolean, release: Runnable,
    ): Boolean

    companion object {
        private val sharedAnalyzerExecutor = Executors.newSingleThreadExecutor()
        private val sharedProcessorExecutor = Executors.newSingleThreadExecutor()
        private val sharedCaptureExecutor = Executors.newSingleThreadExecutor()

        private val FORMAT_BY_NAME: Map<String, Int> = mapOf(
            "qr" to Barcode.FORMAT_QR_CODE,
            "ean13" to Barcode.FORMAT_EAN_13,
            "ean8" to Barcode.FORMAT_EAN_8,
            "upce" to Barcode.FORMAT_UPC_E,
            "code128" to Barcode.FORMAT_CODE_128,
            "code39" to Barcode.FORMAT_CODE_39,
            "code93" to Barcode.FORMAT_CODE_93,
            "pdf417" to Barcode.FORMAT_PDF417,
            "aztec" to Barcode.FORMAT_AZTEC,
            "dataMatrix" to Barcode.FORMAT_DATA_MATRIX,
        )
        private val NAME_BY_FORMAT: Map<Int, String> =
            FORMAT_BY_NAME.entries.associate { (name, format) -> format to name }
    }
}
