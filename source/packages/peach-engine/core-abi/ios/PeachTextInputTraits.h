#pragma once
#import <UIKit/UIKit.h>

static inline UIReturnKeyType PeachReturnKeyType(id value) {
  if (![value isKindOfClass:NSString.class]) return UIReturnKeyDefault;
  static NSDictionary<NSString*, NSNumber*>* keys = @{
    @"done": @(UIReturnKeyDone), @"go": @(UIReturnKeyGo), @"next": @(UIReturnKeyNext),
    @"search": @(UIReturnKeySearch), @"send": @(UIReturnKeySend),
    @"emergency-call": @(UIReturnKeyEmergencyCall), @"google": @(UIReturnKeyGoogle),
    @"join": @(UIReturnKeyJoin), @"route": @(UIReturnKeyRoute), @"yahoo": @(UIReturnKeyYahoo),
    @"continue": @(UIReturnKeyContinue),
  };
  return static_cast<UIReturnKeyType>(keys[value].integerValue);
}

static inline UITextContentType PeachTextContentType(id value) {
  if (![value isKindOfClass:NSString.class]) return @"";
  static NSDictionary* types = @{
    @"URL": UITextContentTypeURL, @"addressCity": UITextContentTypeAddressCity,
    @"addressCityAndState": UITextContentTypeAddressCityAndState, @"addressState": UITextContentTypeAddressState,
    @"countryName": UITextContentTypeCountryName, @"creditCardNumber": UITextContentTypeCreditCardNumber,
    @"emailAddress": UITextContentTypeEmailAddress, @"familyName": UITextContentTypeFamilyName,
    @"fullStreetAddress": UITextContentTypeFullStreetAddress, @"givenName": UITextContentTypeGivenName,
    @"jobTitle": UITextContentTypeJobTitle, @"location": UITextContentTypeLocation,
    @"middleName": UITextContentTypeMiddleName, @"name": UITextContentTypeName,
    @"namePrefix": UITextContentTypeNamePrefix, @"nameSuffix": UITextContentTypeNameSuffix,
    @"nickname": UITextContentTypeNickname, @"organizationName": UITextContentTypeOrganizationName,
    @"postalCode": UITextContentTypePostalCode, @"streetAddressLine1": UITextContentTypeStreetAddressLine1,
    @"streetAddressLine2": UITextContentTypeStreetAddressLine2, @"sublocality": UITextContentTypeSublocality,
    @"telephoneNumber": UITextContentTypeTelephoneNumber, @"username": UITextContentTypeUsername,
    @"password": UITextContentTypePassword, @"newPassword": UITextContentTypeNewPassword,
    @"oneTimeCode": UITextContentTypeOneTimeCode, @"dateTime": UITextContentTypeDateTime,
    @"flightNumber": UITextContentTypeFlightNumber,
    @"shipmentTrackingNumber": UITextContentTypeShipmentTrackingNumber,
    @"creditCardExpiration": UITextContentTypeCreditCardExpiration,
    @"creditCardExpirationMonth": UITextContentTypeCreditCardExpirationMonth,
    @"creditCardExpirationYear": UITextContentTypeCreditCardExpirationYear,
    @"creditCardSecurityCode": UITextContentTypeCreditCardSecurityCode,
    @"creditCardType": UITextContentTypeCreditCardType, @"creditCardName": UITextContentTypeCreditCardName,
    @"creditCardGivenName": UITextContentTypeCreditCardGivenName,
    @"creditCardMiddleName": UITextContentTypeCreditCardMiddleName,
    @"creditCardFamilyName": UITextContentTypeCreditCardFamilyName, @"birthdate": UITextContentTypeBirthdate,
    @"birthdateDay": UITextContentTypeBirthdateDay, @"birthdateMonth": UITextContentTypeBirthdateMonth,
    @"birthdateYear": UITextContentTypeBirthdateYear, @"cellularEID": UITextContentTypeCellularEID,
    @"cellularIMEI": UITextContentTypeCellularIMEI,
  };
  return types[value] ?: @"";
}
