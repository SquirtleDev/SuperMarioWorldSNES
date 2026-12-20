#import <UIKit/UIKit.h>
/* Strong SmwHaptic for Apple platforms; src/smw_features.c provides a weak
 * no-op elsewhere. strength 1 = button press (light), 2 = heavy (reserved). */
void SmwHaptic(int strength) {
  static UIImpactFeedbackGenerator *light, *heavy;
  dispatch_async(dispatch_get_main_queue(), ^{
    if (!light) {
      light = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
      heavy = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleHeavy];
      [light prepare]; [heavy prepare];
    }
    if (strength >= 2) [heavy impactOccurred]; else [light impactOccurred];
  });
}
