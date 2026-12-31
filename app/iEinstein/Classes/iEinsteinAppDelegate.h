// ==============================
// File:			iEinsteinAppDelegate.h
// Project:			Einstein
//
// Copyright 2010 by Matthias Melcher (einstein@matthiasm.com).
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along
// with this program; if not, write to the Free Software Foundation, Inc.,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
// ==============================
// $Id$
// ==============================

#import <UIKit/UIKit.h>

@class iEinsteinViewController;

@interface iEinsteinAppDelegate : NSObject <UIApplicationDelegate> {
	IBOutlet UIWindow* window;
	IBOutlet iEinsteinViewController* viewController;
}

#ifdef USE_STORYBOARDS
@property (retain, nonatomic) IBOutlet UIWindow* window;
@property (retain, nonatomic) IBOutlet iEinsteinViewController* viewController;
#endif

- (void)share:(NSString*)data;

// NSUserDefaultsDidChangeNotification

@end

#ifdef USE_STORYBOARDS
// UIKit requires the scene life cycle for apps built with current SDKs.
// UIKit loads the storyboard (UISceneStoryboardFile in the Info.plist) into
// this delegate's window. The scene delegate hands the view controller to the
// app delegate and starts and stops the emulator when the scene becomes active
// or inactive (the app delegate's applicationDidBecomeActive: and
// applicationWillResignActive: are not called in the scene life cycle).
@interface iEinsteinSceneDelegate : UIResponder <UIWindowSceneDelegate>

@property (strong, nonatomic) UIWindow* window;

@end
#endif
