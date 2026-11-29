/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : Stone_HMI_Recv.c
  * Description        : Code for Stone HMI Recv and analysis applications
                         Developers who transplant the STONE HMI library generally only need to modify this file;
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2024 STONE.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/


/* USER CODE BEGIN Includes */
#include <Arduino.h>
#include "Stone_HMI_Define.h"



/* USER CODE END Includes */


/* USER CODE BEGIN Stone_HMI_Recv */

#define UART_BUFFER_MAX_LEN 1024
uint8_t Uart_RecvTotalBuf[UART_BUFFER_MAX_LEN] = {0};
uint16_t Uart_RevTotalLen = 0;
HMI_ProtocolMsg hmi_msg;

/*********************************************************************************************************
**  @FunctionName               CRC16_CCITT
**  @Description                Stone HMI Calculate CRC16 checksum
**  @InputParam                 buf:	data
**                              len:    data len
**  @OutputParam				NONE
**  @ReturnValue                CRC16 value
**
*********************************************************************************************************/
uint16_t CRC16_CCITT(const uint8_t *buf, size_t len)
{
    uint16_t CRC16 = 0xFFFF;
    while (len--)
    {
        CRC16 ^= *buf++;
        for (uint8_t i = 0; i < 8; i++)
        {
            if (CRC16 & 0x0001)
            {
                CRC16 >>= 1;
                CRC16 ^= 0xA001;
            } else
            {
                CRC16 >>= 1;
            }
        }
    }
    return CRC16;
}

/*********************************************************************************************************
**  @FunctionName               Uart_GUI_Data_Analysis
**  @Description                Parsing Uart port related HMI commands
**  @InputParam                 rev:	uart rev data
**                              size:    data len
**  @OutputParam				NONE
**  @ReturnValue                0:Fail; 1:OK
**
*********************************************************************************************************/
uint8_t Uart_HMI_Data_Analysis(uint8_t *rev, uint16_t size)
{
    uint8_t ret = 0;
//    uint16_t tempCRC = 0;
    uint16_t len = 0;
//    uint32_t temp = 0;
    uint16_t temp_crc = 0;
    uint16_t temp_len = 0;
    uint16_t next_start_index = 0;


    if(rev==NULL || size <= 0)
    {
        return ret;
    }

    /*
    header     CMD     len           data        trailer       CRC
    53 54 3C  10 02   00 06   73 75 6D 36 06 03   3E 45 54   E8 58
    00 01 02  03 04   05 06   07 08 09 10 11 12   13 14 15   16 17
    */
    if(Uart_RevTotalLen+size <= UART_BUFFER_MAX_LEN)
    {
        memcpy(&Uart_RecvTotalBuf[Uart_RevTotalLen],  rev, size);
        Uart_RevTotalLen += size;
    }
    else
    {
        temp_len = abs(Uart_RevTotalLen - next_start_index);
        memcpy(&Uart_RecvTotalBuf[0], &Uart_RecvTotalBuf[next_start_index], temp_len);
        memcpy(&Uart_RecvTotalBuf[temp_len], rev, size);
        Uart_RevTotalLen = temp_len + size;
        next_start_index = 0;
    }
//    printf("Uart_RevTotalLen = %d\n", Uart_RevTotalLen);
    if(Uart_RevTotalLen > 12)/* The minimum length of a frame of data is greater than 12 bytes */
    {
        for(int i=next_start_index; i<Uart_RevTotalLen; i++)
        {
            if(Uart_RecvTotalBuf[i] == HMI_DATA_HEARD1 && (i+12)<Uart_RevTotalLen && Uart_RecvTotalBuf[i+1] == HMI_DATA_HEARD2 && Uart_RecvTotalBuf[i+2] == HMI_DATA_HEARD3) /* find the header */
            {
                len = (Uart_RecvTotalBuf[i+5]<<8) | Uart_RecvTotalBuf[i+6];
                if(Uart_RecvTotalBuf[i+len+7]==HMI_DATA_END1 && (i+len+7+5)<=Uart_RevTotalLen && Uart_RecvTotalBuf[i+len+7+1] == HMI_DATA_END2 && Uart_RecvTotalBuf[i+len+7+2] == HMI_DATA_END3)
                {
                    temp_crc = CRC16_CCITT(&Uart_RecvTotalBuf[i], len+7+3);
                    if(temp_crc == ((Uart_RecvTotalBuf[i+len+7+3]<<8)|Uart_RecvTotalBuf[i+len+7+4]))
                    {
                        hmi_msg.len = len;
//                                hmi_msg.crc = temp_crc;
                        hmi_msg.cmd = (Uart_RecvTotalBuf[i+3]<<8) | Uart_RecvTotalBuf[i+4];
                        if (len <= HMI_MAX_DATA_LEN) { memcpy(hmi_msg.data, &Uart_RecvTotalBuf[i+7], len); } else { return 0; }
                        next_start_index = i+len+7+5; /* Next frame data */
                        i = next_start_index-1;
                        ret = 1;
//                        printf("crc ok %04X, len %d, next %d\n",temp_crc, len, next_start_index);
                        // for(int i=0;i<next_start_index;i++)
                        // {
                        //   Serial.print(Uart_RecvTotalBuf[i],HEX);
                        //   Serial.print(" ");
                        // }
                        // Serial.println();
                    }
                }

            }
        }
        if(next_start_index>=Uart_RevTotalLen)
        {
//            printf("data deal done\n");
            next_start_index = 0;
            Uart_RevTotalLen = 0;
        }
        else
        {
            Serial.print("data deal error-------------------------");
            Serial.print(Uart_RevTotalLen);
            Serial.println(next_start_index);
        }

    }

    return ret;
}


/* USER CODE END Thread_GUI */


