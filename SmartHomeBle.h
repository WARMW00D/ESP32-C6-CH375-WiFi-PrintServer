#pragma once
#include "SmartHomeTelemetry.h"
#ifndef PRINTSERVER_BTHOME
#define PRINTSERVER_BTHOME 1
#endif
#if PRINTSERVER_BTHOME
#include <BLEDevice.h>
#include <BLEAdvertising.h>
#endif
namespace smarthome {
class Beacon {
  bool initialized_=false, active_=false;
  uint32_t last_=0;
  std::vector<uint8_t> previous_;
public:
  bool active()const{return active_;}
  void update(bool enable,unsigned seconds,const Status& status) {
#if PRINTSERVER_BTHOME
    if(!enable){if(active_){BLEDevice::getAdvertising()->stop();active_=false;}return;}
    auto data=bthome(status);
    if(initialized_&&uint32_t(millis()-last_)<1000u)return;
    if(active_&&data==previous_&&uint32_t(millis()-last_)<seconds*1000u)return;
    if(!initialized_){BLEDevice::init("PrintServer");initialized_=true;}
    auto* adv=BLEDevice::getAdvertising();
    if(active_){if(!adv->stop()){last_=millis();return;}active_=false;}
    BLEAdvertisementData packet;
    packet.setFlags(0x06);
    String binary;
    binary.concat(reinterpret_cast<const char*>(data.data()),data.size());
    packet.setServiceData(BLEUUID(uint16_t(0xFCD2)),binary);
    packet.setShortName("PS");
    adv->setScanResponse(false);
#if defined(CONFIG_NIMBLE_ENABLED)
    adv->setAdvertisementType(BLE_GAP_CONN_MODE_NON);
#else
    adv->setAdvertisementType(ADV_TYPE_NONCONN_IND);
#endif
    // 1 second advertising, cached measurements refreshed at the configured interval.
    adv->setMinInterval(1600);adv->setMaxInterval(1600);
    active_=adv->setAdvertisementData(packet)&&adv->start();
    last_=millis();previous_=data;
#else
    (void)enable;(void)seconds;(void)status;
#endif
  }
};
}
