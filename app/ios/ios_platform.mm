// The phone's own calls: the app's folders, and its audio session watched (ios_platform.hpp). Objective-C++,
// built with ARC for iOS alone (cmake/ios.cmake). Written against Apple's documented Foundation and AVFoundation
// calls (NSSearchPathForDirectoriesInDomains, AVAudioSession's interruption and route-change notices); not built
// on the desk, so the owner's Xcode build is the first to compile it (docs/dev/ios.md says what to send back).

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <cstdio>

#include "ios_platform.hpp"
#include "../app_life.hpp"

namespace apotheca {
namespace ios {

namespace {

std::string folderOf(NSSearchPathDirectory which) {
    @autoreleasepool {
        NSArray<NSString*>* paths = NSSearchPathForDirectoriesInDomains(which, NSUserDomainMask, YES);
        NSString* path = paths.firstObject;
        return path ? std::string(path.fileSystemRepresentation) : std::string();
    }
}

Uint32 gSoundType = 0;
id gInterrupted = nil; // the two watchers (kept: the notification centre needs them to stop watching, which never comes)
id gRouteChanged = nil;

void push(SoundNews news) {
    SDL_Event event;
    SDL_zero(event);
    event.type = gSoundType;
    event.user.code = static_cast<Sint32>(news);
    SDL_PushEvent(&event); // (safe from any thread: the program's loop reads it, app_life.cpp)
}

} // namespace

std::string documentsFolder() { return folderOf(NSDocumentDirectory); }
std::string cachesFolder() { return folderOf(NSCachesDirectory); }

void preferBuffer(int rate, int frames) {
    @autoreleasepool {
        AVAudioSession* session = [AVAudioSession sharedInstance];
        NSError* error = nil;
        if (rate > 0 && ![session setPreferredSampleRate:rate error:&error])
            std::printf("audio session: no %d Hz (%s)\n", rate, error.localizedDescription.UTF8String);
        error = nil;
        if (rate > 0 && frames > 0 && ![session setPreferredIOBufferDuration:static_cast<NSTimeInterval>(frames) / rate error:&error])
            std::printf("audio session: no buffer of %d frames (%s)\n", frames, error.localizedDescription.UTF8String);
        NSString* out = session.currentRoute.outputs.firstObject.portName;
        std::printf("audio session: %.0f Hz, a buffer of %.1f ms, out through %s\n", session.sampleRate, session.IOBufferDuration * 1000.0,
                    out ? out.UTF8String : "?");
    }
}

void watchSound(Uint32 eventType) {
    if (gInterrupted || eventType == 0) return; // (once)
    gSoundType = eventType;
    NSNotificationCenter* centre = [NSNotificationCenter defaultCenter];
    AVAudioSession* session = [AVAudioSession sharedInstance];
    // A call, Siri, an alarm: the sound is taken (SDL pauses its queue itself) and later given back (SDL starts it).
    gInterrupted = [centre addObserverForName:AVAudioSessionInterruptionNotification
                                       object:session
                                        queue:nil
                                   usingBlock:^(NSNotification* note) {
                                       NSNumber* type = note.userInfo[AVAudioSessionInterruptionTypeKey];
                                       if (!type) return;
                                       push(type.unsignedIntegerValue == AVAudioSessionInterruptionTypeBegan ? SoundNews::Taken : SoundNews::Given);
                                   }];
    // The way out gone (headphones pulled out, the controller taken off): the song stops, as a music app's does,
    // rather than go on out of the phone's own speaker.
    gRouteChanged = [centre addObserverForName:AVAudioSessionRouteChangeNotification
                                        object:session
                                         queue:nil
                                    usingBlock:^(NSNotification* note) {
                                        NSNumber* reason = note.userInfo[AVAudioSessionRouteChangeReasonKey];
                                        if (reason && reason.unsignedIntegerValue == AVAudioSessionRouteChangeReasonOldDeviceUnavailable)
                                            push(SoundNews::OutGone);
                                    }];
}

// The clicks a finger feels on the panel (platform::Feel, in its order): a selection tick for a detent, a light impact
// for a grab and a press, a soft one for a release, rigid for a switch thrown, medium for an end stop. Made once, kept.
namespace {
UISelectionFeedbackGenerator* gDetent = nil;
UIImpactFeedbackGenerator* gLight = nil;
UIImpactFeedbackGenerator* gSoft = nil;
UIImpactFeedbackGenerator* gRigid = nil;
UIImpactFeedbackGenerator* gMedium = nil;

void makeGenerators() {
    if (gDetent) return;
    gDetent = [[UISelectionFeedbackGenerator alloc] init];
    gLight = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    gSoft = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleSoft];
    gRigid = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleRigid];
    gMedium = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium];
}
} // namespace

void feelSoon() {
    makeGenerators();
    [gDetent prepare];
    [gLight prepare];
    [gSoft prepare];
    [gRigid prepare];
    [gMedium prepare];
}

void feel(int what) {
    makeGenerators();
    switch (what) {
    case 0: [gLight impactOccurred]; break;  // Grab
    case 1: [gDetent selectionChanged]; break; // Detent
    case 2: [gRigid impactOccurred]; break;  // Throw
    case 3: [gMedium impactOccurred]; break; // EndStop
    case 4: [gLight impactOccurred]; break;  // Press
    case 5: [gSoft impactOccurred]; break;   // Release
    default: break;
    }
}

} // namespace ios
} // namespace apotheca
