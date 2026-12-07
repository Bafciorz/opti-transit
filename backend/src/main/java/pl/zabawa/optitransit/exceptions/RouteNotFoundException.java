package pl.zabawa.optitransit.exceptions;

public class RouteNotFoundException extends OptiTransitException {

    public RouteNotFoundException(String message) {
        super(ErrorCode.ROUTE_NOT_FOUND, message);
    }
}
