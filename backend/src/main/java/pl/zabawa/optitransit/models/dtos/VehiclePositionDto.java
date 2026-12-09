package pl.zabawa.optitransit.models.dtos;

import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

import java.time.Instant;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
public class VehiclePositionDto {

    private String vehicleId;
    private String routeId;
    private String routeShortName;
    private Integer routeType;
    private String routeColor;
    private String routeTextColor;
    private String brigade;
    private Double latitude;
    private Double longitude;
    private String vehicleLabel;
    private Instant time;
    private Instant fetchedAt;
}
