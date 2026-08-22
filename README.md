# P2Volvo-ESP32Transciever
This is a kinda fork on the VolvoP2-Informer but made with a esp32 for more versitility and customization. Attached are the photos of the build and code of the use.

Insperations - Dr Pioneer https://github.com/drpioneer/Volvo-P2-informer 
              prometey1982 https://github.com/prometey1982/VolvoTools
              Alfaa123 https://github.com/Alfaa123/Volvo-CAN-Gauge 

As of right now this is just a mockup i have built that i need to diagnoise to finish , first trying to get Reading of the Highspeed can to be able to display and datalog , then once i get enough study work with Transmit on High&Low Speed CanBus Sides
I am connecting my 2009 volvo s60 2.5t AWD to device i have not tested on others but from reading it seems from 2005-2009 cars with the 2.5t will work correctly , HighSpeed can bus is being read at 500kbps and the LowSpeed at 125kbps
Current Code uploaded just sends all information to a webpage so i can view on laptop for debugging device , currently having problem actually getting any messages sent to me 


Parts used - 
x1 Waveshare esp32-c6-devboard [https://aliexpress.ru/item/1005011993360559.html](https://a.co/d/04GHyPyL)
x1 Lm2596 dc-dc step down [https://aliexpress.ru/item/1005009744058723.html](https://a.co/d/0aVbxE5N)
x2 SN65HVD230 CanBus Board [https://aliexpress.ru/item/1005012395061904.html](https://a.co/d/07S3TFxK)
x1 OBD2 Breakout Cable 16p[ https://aliexpress.ru/item/1005004199961075.html](https://www.amazon.com/dp/B07F16GPMB?ref_=cm_sw_r_cp_ud_dp_5C4DRQT4BQXKREHFA5VG)

x1 PCB Perferated board 
Then Solder iron , tin wire , flux , solid core cable etc for small parts xaxa 


With the highspeed can bus which are on the OBD2 Pins #6-High #14-Low to the Sn65 i am able to receive the signals on both sides of the ECU , i have not gotten to low speed Rx nor tx yet 

When building verify everything , All power Input and outputs , contiunty for shorts and make sure solder are not cold , and visually just to make sure everythiung look correct and wires are connected to right pins , i had a mess up when connecting my highspeed to the 
MCU and was off the gpio pin by 1 pin xaxa  

<img width="2160" height="2880" alt="image" src="https://github.com/user-attachments/assets/23013c0e-2a2b-416b-8615-da7c3337e623" />

Set the Lm2596 to output of 5v +-.1 , this powers the ESP32 It self since the c6 only has 2 power IO 
<img width="2160" height="2880" alt="image" src="https://github.com/user-attachments/assets/d0f699c0-4db8-418f-a3cb-a079cac0b487" />

Solder Esp In and wire the 3.3v and GND to Power on pcb board , i also solder the sn65 can boards in so each pin is in its own line 
<img width="2160" height="2880" alt="image" src="https://github.com/user-attachments/assets/491121ac-a7cf-4f95-ae21-1c2a97531dfc" />

Wire the Rx & Tx of both can busses to the setted GPIO i use GPIO #4&5 For HighspeedCan and #21&22 For LowSpeedCan 
<img width="2160" height="2880" alt="image" src="https://github.com/user-attachments/assets/639bc8e2-d157-4d7e-bbab-84c0abd1309a" />

Installed wires 5v VOut and VoutGND from lm2596 
<img width="2880" height="2160" alt="image" src="https://github.com/user-attachments/assets/d7dadd38-c187-4ee8-adf7-a03e8aa96d62" />

Connect the obd2 Pins to the two can bus lines , #6 For Highspeed High # 14 Highspeed Low / And #3 For Lowspeed High and #11 For Lowspeed Low
<img width="2160" height="2880" alt="image" src="https://github.com/user-attachments/assets/095b9ac0-42d9-4491-a0c8-f95ce007746d" />

Full default display with working params. Now fixed (note the Oil Temp is the Haladex oil temp and my DEM is broken) 
<img width="1920" height="1080" alt="Screenshot_20260822_095238" src="https://github.com/user-attachments/assets/9e6c4342-fb3c-4833-b173-8b016e299723" />



Schematic Drawing just for verification 
<img width="1568" height="667" alt="image" src="https://github.com/user-attachments/assets/971f2314-87b0-4ec7-84ff-66ae3a48e7a1" />

