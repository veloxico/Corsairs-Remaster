// usage: ll list.txt ; each line: in.rgba w h out.rgba  (2x), RGBA8 raw
import VideoToolbox
import Foundation
let lines=try! String(contentsOfFile:CommandLine.arguments[1],encoding:.utf8).split(separator:"\n")
func mk(_ w:Int,_ h:Int,_ f:OSType,_ attrs:[String:Any])->CVPixelBuffer{ var b:CVPixelBuffer?; var a=attrs; a[kCVPixelBufferPixelFormatTypeKey as String]=f; a[kCVPixelBufferIOSurfacePropertiesKey as String]=[String:Any](); let r=CVPixelBufferCreate(nil,w,h,f,a as CFDictionary,&b); if r != 0 {fatalError("cvpb \(r)")}; return b! }
var procs:[String:(VTFrameProcessor,VTLowLatencySuperResolutionScalerConfiguration)]=[:]
var xf:VTPixelTransferSession?; VTPixelTransferSessionCreate(allocator:nil,pixelTransferSessionOut:&xf)
func tag(_ b:CVPixelBuffer){ CVBufferSetAttachment(b,kCVImageBufferYCbCrMatrixKey,kCVImageBufferYCbCrMatrix_ITU_R_709_2,.shouldPropagate);CVBufferSetAttachment(b,kCVImageBufferColorPrimariesKey,kCVImageBufferColorPrimaries_ITU_R_709_2,.shouldPropagate);CVBufferSetAttachment(b,kCVImageBufferTransferFunctionKey,kCVImageBufferTransferFunction_ITU_R_709_2,.shouldPropagate)}
func fmtOf(_ a:[String:Any])->OSType{ let v=a[kCVPixelBufferPixelFormatTypeKey as String]; if let x=v as? NSNumber{return x.uint32Value}; if let x=v as? [NSNumber]{return x[0].uint32Value}; fatalError("fmt")}
var n:Int64=0
for l in lines { let p=l.split(separator:"\t").map(String.init); let w=Int(p[1])!,h=Int(p[2])!
 let key="\(w)x\(h)"
 if procs[key]==nil { let c=VTLowLatencySuperResolutionScalerConfiguration(frameWidth:w,frameHeight:h,scaleFactor:2); let q=VTFrameProcessor(); do{try q.startSession(configuration:c)}catch{print("ERR",key,error);continue}
   if procs.isEmpty {print("formats",c.sourcePixelBufferAttributes)}
   procs[key]=(q,c) }
 let (q,c)=procs[key]!
 let fmt=fmtOf(c.sourcePixelBufferAttributes as! [String:Any])
 let d=try! Data(contentsOf:URL(fileURLWithPath:p[0]))
 let bg=mk(w,h,kCVPixelFormatType_32BGRA,[:]);tag(bg)
 CVPixelBufferLockBaseAddress(bg,[]);let bp=CVPixelBufferGetBaseAddress(bg)!.assumingMemoryBound(to:UInt8.self),bs=CVPixelBufferGetBytesPerRow(bg)
 d.withUnsafeBytes{(r:UnsafeRawBufferPointer) in let s=r.bindMemory(to:UInt8.self); for y in 0..<h{for x in 0..<w{let i=(y*w+x)*4,o=y*bs+x*4;bp[o]=s[i+2];bp[o+1]=s[i+1];bp[o+2]=s[i];bp[o+3]=255}}}
 CVPixelBufferUnlockBaseAddress(bg,[])
 let src=mk(w,h,fmt,c.sourcePixelBufferAttributes as! [String:Any]);tag(src)
 var e=VTPixelTransferSessionTransferImage(xf!,from:bg,to:src); if e != 0{print("xfer",e)}
 let dst=mk(w*2,h*2,fmt,c.destinationPixelBufferAttributes as! [String:Any]);tag(dst)
 n+=1
 let t=CMTime(value:n,timescale:30)
 let sf=VTFrameProcessorFrame(buffer:src,presentationTimeStamp:t)!,df=VTFrameProcessorFrame(buffer:dst,presentationTimeStamp:t)!
 let prm=VTLowLatencySuperResolutionScalerParameters(sourceFrame:sf,destinationFrame:df)
 let sem=DispatchSemaphore(value:0); var er:Error?
 q.process(parameters:prm){_,x in er=x;sem.signal()}; sem.wait(); if let x=er{print("ERR",p[0],x);continue}
 let ob=mk(w*2,h*2,kCVPixelFormatType_32BGRA,[:]); tag(ob); e=VTPixelTransferSessionTransferImage(xf!,from:dst,to:ob); if e != 0{print("xfer2",e)}
 CVPixelBufferLockBaseAddress(ob,.readOnly);let op=CVPixelBufferGetBaseAddress(ob)!.assumingMemoryBound(to:UInt8.self),os=CVPixelBufferGetBytesPerRow(ob)
 var o=Data(count:w*h*16);o.withUnsafeMutableBytes{(r:UnsafeMutableRawBufferPointer) in let s=r.bindMemory(to:UInt8.self);for y in 0..<h*2{for x in 0..<w*2{let i=(y*w*2+x)*4,k=y*os+x*4;s[i]=op[k+2];s[i+1]=op[k+1];s[i+2]=op[k];s[i+3]=255}}}
 CVPixelBufferUnlockBaseAddress(ob,.readOnly)
 try! o.write(to:URL(fileURLWithPath:p[3]))
}
print("done",n)
