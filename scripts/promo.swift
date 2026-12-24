// Makes promo.vid, the clips that play when Kim's photo is held. Run on a Mac:
//   swift scripts/promo.swift promo.vid film.mp4 teaser.mp4
//   scp promo.vid raspi:cat-medicine-dashboard/
// Clips are cropped to fill the panel, turned to its native portrait so the Pi
// never rotates a frame, and written as H.264 access units, each with a
// little-endian 32-bit length in front. No container, so no parser on the Pi.
import AVFoundation
import CoreImage
import VideoToolbox

let W = 720, H = 1280, FPS: Int32 = 30
let args = CommandLine.arguments
guard args.count > 2 else { fatalError("usage: promo.swift <out.vid> <clip>...") }
FileManager.default.createFile(atPath: args[1], contents: nil)
let out = FileHandle(forWritingAtPath: args[1])!

func emit(_ sb: CMSampleBuffer) {
  let start: [UInt8] = [0, 0, 0, 1]
  var au = Data()
  let att = CMSampleBufferGetSampleAttachmentsArray(sb, createIfNecessary: false) as? [[CFString: Any]]
  if att?.first?[kCMSampleAttachmentKey_NotSync] as? Bool != true { // keyframe: parameter sets first
    for i in 0..<2 {
      var p: UnsafePointer<UInt8>?, n = 0
      CMVideoFormatDescriptionGetH264ParameterSetAtIndex(CMSampleBufferGetFormatDescription(sb)!, parameterSetIndex: i,
        parameterSetPointerOut: &p, parameterSetSizeOut: &n, parameterSetCountOut: nil, nalUnitHeaderLengthOut: nil)
      au += start; au.append(p!, count: n)
    }
  }
  let bb = CMSampleBufferGetDataBuffer(sb)!, len = CMBlockBufferGetDataLength(bb)
  var d = [UInt8](repeating: 0, count: len)
  CMBlockBufferCopyDataBytes(bb, atOffset: 0, dataLength: len, destination: &d)
  var o = 0
  while o + 4 <= len {
    let n = Int(d[o]) << 24 | Int(d[o + 1]) << 16 | Int(d[o + 2]) << 8 | Int(d[o + 3])
    au += start; au += d[(o + 4)..<(o + 4 + n)]; o += 4 + n
  }
  var size = UInt32(au.count).littleEndian
  out.write(Data(bytes: &size, count: 4)); out.write(au)
}

var enc: VTCompressionSession!
VTCompressionSessionCreate(allocator: nil, width: Int32(W), height: Int32(H), codecType: kCMVideoCodecType_H264,
  encoderSpecification: nil, imageBufferAttributes: nil, compressedDataAllocator: nil,
  outputCallback: { _, _, status, _, sb in
    guard status == noErr, let sb else { fatalError("encode \(status)") }
    emit(sb)
  }, refcon: nil, compressionSessionOut: &enc)
for (k, v) in [
  (kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_High_4_0 as CFTypeRef),
  (kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse), // decode order is display order
  (kVTCompressionPropertyKey_AverageBitRate, 3_000_000 as CFNumber),
  (kVTCompressionPropertyKey_MaxKeyFrameInterval, 300 as CFNumber),
  (kVTCompressionPropertyKey_ExpectedFrameRate, FPS as CFNumber),
] { VTSessionSetProperty(enc, key: k, value: v) }

let ci = CIContext()
var n = 0
for path in args.dropFirst(2) {
  let asset = AVURLAsset(url: URL(fileURLWithPath: path)), reader = try AVAssetReader(asset: asset)
  let track = asset.tracks(withMediaType: .video)[0]
  let src = AVAssetReaderTrackOutput(track: track, outputSettings: [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA])
  reader.add(src); reader.startReading()
  let keep = max(1, Int((track.nominalFrameRate / Float(FPS)).rounded())) // 60 fps clips: every other frame
  var i = 0, first = true
  while let sb = src.copyNextSampleBuffer() {
    guard let px = CMSampleBufferGetImageBuffer(sb) else { continue }
    i += 1
    if (i - 1) % keep != 0 { continue }
    var im = CIImage(cvPixelBuffer: px)
    let s = max(CGFloat(H) / im.extent.width, CGFloat(W) / im.extent.height)
    im = im.transformed(by: .init(scaleX: s, y: s))
    im = im.transformed(by: .init(translationX: (CGFloat(H) - im.extent.width) / 2, y: (CGFloat(W) - im.extent.height) / 2))
    // screen right is the panel's top, screen top its left edge
    im = im.transformed(by: CGAffineTransform(a: 0, b: 1, c: -1, d: 0, tx: CGFloat(W), ty: 0))
    var dst: CVPixelBuffer?
    CVPixelBufferCreate(nil, W, H, kCVPixelFormatType_32BGRA, [kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary, &dst)
    ci.render(im, to: dst!, bounds: CGRect(x: 0, y: 0, width: W, height: H), colorSpace: CGColorSpace(name: CGColorSpace.itur_709)!)
    VTCompressionSessionEncodeFrame(enc, imageBuffer: dst!, presentationTimeStamp: CMTime(value: CMTimeValue(n), timescale: FPS),
      duration: .invalid, frameProperties: first ? [kVTEncodeFrameOptionKey_ForceKeyFrame: true] as CFDictionary : nil,
      sourceFrameRefcon: nil, infoFlagsOut: nil)
    first = false; n += 1
  }
  guard reader.status == .completed else { fatalError("\(path): \(String(describing: reader.error))") }
}
VTCompressionSessionCompleteFrames(enc, untilPresentationTimeStamp: .invalid)
print("\(args[1]): \(n) frames, \(out.offsetInFile / 1024) KB")
