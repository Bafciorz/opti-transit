package pl.zabawa.optitransit.models.responses;

import com.fasterxml.jackson.annotation.JsonAlias;
import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;
import pl.zabawa.optitransit.models.dtos.JourneyDto;
import pl.zabawa.optitransit.models.dtos.RoutingStatsDto;

import java.util.List;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
@JsonIgnoreProperties(ignoreUnknown = true)
public class RoutePlanResponse {

    private boolean ok;

    @JsonAlias("error_message")
    private String errorMessage;

    @JsonAlias("effective_date")
    private String effectiveDate;

    private String weekday;

    @JsonAlias("matched_calendar_date")
    private String matchedCalendarDate;

    @JsonAlias("calendar_fallback_used")
    private boolean calendarFallbackUsed;

    @JsonAlias("effective_departure")
    private String effectiveDeparture;

    @JsonAlias("origin_label")
    private String originLabel;

    @JsonAlias("origin_stop_count")
    private Integer originStopCount;

    @JsonAlias("destination_label")
    private String destinationLabel;

    @JsonAlias("destination_stop_count")
    private Integer destinationStopCount;

    private RoutingStatsDto stats;
    private List<JourneyDto> journeys;
}
