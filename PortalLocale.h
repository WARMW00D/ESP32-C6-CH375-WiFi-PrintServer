#pragma once
#include <Arduino.h>
#include <string>
#include <cstring>
inline String portalLabel(const char* en,const char* ru){
    return String("<span data-ru='")+ru+"'>"+en+"</span>";
}
inline String portalStatusLabel(const String& status){
    if(status=="No compatible supplies interface detected / Интерфейс не найден")return portalLabel("No compatible supplies interface detected","Совместимый интерфейс расходников не найден");
    if(status=="No valid levels / Нет данных")return portalLabel("No valid levels","Нет данных об уровне");
    if(status=="Partial USB reply / Неполный ответ USB")return portalLabel("Partial USB reply","Неполный ответ USB");
    if(status=="All CMYK fields received")return portalLabel("All CMYK values received","Все данные CMYK получены");
    if(status=="OK")return portalLabel("OK","Данные получены");
    return portalLabel("Not queried","Опрос не выполнялся");
}
inline String portalSupplyDetail(const std::string& detail){
    if(detail=="All cartridge values received; XML trailer incomplete.")return portalLabel("All cartridge values received; XML trailer incomplete.","Все значения расходников получены; окончание XML неполное.");
    if(detail=="Partial USB reply: only fully received values shown.")return portalLabel("Partial USB reply: only fully received values shown.","Неполный ответ USB: показаны только полностью полученные значения.");
    if(detail=="Supply empty")return portalLabel("Supply empty","Картридж пуст");
    if(detail=="Supply missing")return portalLabel("Supply missing","Картридж отсутствует");
    if(detail=="Supply low")return portalLabel("Supply low","Низкий уровень расходника");
    return String();
}
inline const char* portalCartridgeColor(const char* name){
    if(!strcmp(name,"Black"))return "k";
    if(!strcmp(name,"Cyan"))return "c";
    if(!strcmp(name,"Magenta"))return "m";
    if(!strcmp(name,"Yellow"))return "y";
    return "color";
}
inline String portalCartridgeLabel(const char* name){
    if(!strcmp(name,"Black"))return portalLabel("Black","Чёрный");
    if(!strcmp(name,"Cyan"))return portalLabel("Cyan","Голубой");
    if(!strcmp(name,"Magenta"))return portalLabel("Magenta","Пурпурный");
    if(!strcmp(name,"Yellow"))return portalLabel("Yellow","Жёлтый");
    return portalLabel("Color","Цветной");
}
inline void portalFinishLocale(String& page,const char* selected){
    // S3 uses NVS UI language; C6 uses the same browser localStorage as its dashboard.
    page += "<script>(function(){var lang='";
    page += selected && strcmp(selected,"en")==0?"en":selected && strcmp(selected,"ru")==0?"ru":"storage";
    page += R"JS(';if(lang==='storage'){try{lang=localStorage.getItem('psLang')||'ru';}catch(e){lang='ru';}}lang=lang==='en'?'en':'ru';document.documentElement.lang=lang;
if(lang==='ru'){document.querySelectorAll('[data-ru]').forEach(function(e){e.textContent=e.getAttribute('data-ru');});var title=document.querySelector('title[data-title-ru]');if(title)document.title=title.getAttribute('data-title-ru');}
})();</script></body></html>)JS";
}

