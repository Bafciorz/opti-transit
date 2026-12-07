package pl.zabawa.optitransit.clients;

import com.fasterxml.jackson.annotation.JsonAlias;
import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

import java.util.List;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
@JsonIgnoreProperties(ignoreUnknown = true)
public class RoutingEngineErrorPayload {

    private Boolean ok;

    @JsonAlias("error_code")
    private String errorCode;

    @JsonAlias({"error_message", "message", "error"})
    private String errorMessage;

    private List<String> suggestions;
}
